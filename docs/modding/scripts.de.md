# Skripte für Kampagnen

[English](scripts.md)

Was in einer Kampagne geschieht, sagen Ziele und Ereignisse in `campaign.json`. Für die meisten Geschichten reicht das. Ein **Skript** ist für den Rest: wenn
etwas ausgerechnet werden muss oder von mehr Dingen abhängt, als eine Bedingung sagen kann. Es ist eine Textdatei in der Sprache
[Lua](https://www.lua.org/manual/5.5/) (Version 5.5). Diese Seite handelt von den Skripten der Kampagnen, und die gibt es nur im Remake.
Auch ein Mod kann ein Skript haben: Was dort anders ist, sagt [`package.md`](package.md) "Script" (englisch), und wie man es auf mehrere Dateien verteilt, steht [unten](#in-einem-mod-mehrere-dateien).

Du brauchst eine Kampagne, die läuft ([hier geht es los](../campaign-first.de.md)), einen Texteditor und `openmoo2-tool`.

## Das erste Skript

**1. Die Datei.** Lege im Ordner deiner Kampagne den Ordner `script` an und darin die Datei `main.lua`:

```lua
on("turn_end", function(event)
  if event.turn == 5 and game.treasury("you") < 100 then
    act.give_money("you", 250)
    act.message("story.help")
  end
end)
```

**2. Ihr Name in `campaign.json`,** neben `variables`:

```json
"script": "script/main.lua",
```

Der Name ist immer dieser. Der Text `story.help` steht in `text/de.json`, wie jeder Text deiner Kampagne. `"you"` ist die `id`, die der Mensch in `empires`
deiner Karte hat, wie in [der ersten Kampagne](../campaign-first.de.md); schreib die deiner Karte.

**3. Prüfen.**

```
openmoo2-tool campaign check meine-kampagne
```

Das sagt dir, was nicht stimmt, mit Datei und Zeile. Es probiert dein Skript auch ohne Spiel aus: jede Funktion, auf jeder Karte, mit erfundenen Antworten, in
einigen Spielzügen (höchstens 16: 1, 20, 100 und die Zahlen deines Skripts, zuerst die auf einer Zeile mit `turn`; die Prüfung sagt, wenn sie Zahlen
ausgelassen hat), ein Kampf auch ohne Ort oder Seite. Die meisten falsch
geschriebenen Namen fallen so gleich auf. Code hinter bestimmten Antworten bleibt vielleicht unprobiert: Spiel die Kampagne auch.

**4. Spielen.**

```
openmoo2 --campaign meine-kampagne
```

Ein fertiges Beispiel: [`the-ledger`](../design/campaign-format/the-ledger), eine Bank, die Geld verleiht und alle zehn Spielzüge ein Zehntel der Kasse zurückwill.

## So funktioniert es

- `on(name, function)` sagt, zu welchem Zeitpunkt eine deiner Funktionen gerufen wird. Einmal für jeden Zeitpunkt, außerhalb aller Funktionen.
- `game.…` **fragt** etwas. `act.…` **befiehlt** etwas.
- **Befehle wirken nach deiner Funktion.** Sie werden gesammelt und ausgeführt, wenn die Funktion ohne Fehler zu Ende ist. Eine Frage nach einem Befehl bekommt
  also noch den alten Wert: Nach `act.add("debt", 10)` ist `game.counter("debt")` so groß wie vorher.
- **Nichts bleibt im Gedächtnis.** Jeder Aufruf beginnt neu, ein `local` deines Skripts lebt nicht bis zum nächsten. Was bleiben soll, ist ein Schalter (flag)
  oder ein Zähler (counter) in `campaign.json` (`variables`). Die stehen im Spielstand, darum geht ein geladenes Spiel genauso weiter.
- **Ein Fehler beendet das Skript** für diese Karte. Was die Funktion bis dahin befohlen hat, geschieht nicht. Der Spieler erfährt es in einem Satz, und das
  Spiel geht ohne das Skript weiter. Damit niemand auf einer Karte festsitzt, deren Ziele nur das Skript erreichen konnte, lässt sie sich dann auch wie ein normales Spiel
  gewinnen. Auf der nächsten Karte ist das Skript wieder dabei.
- **Eine Datei für die ganze Kampagne.** `game.map()` sagt, welche Karte gespielt wird.

## Die Zeitpunkte

Deine Funktion bekommt eine Tabelle, hier heißt sie `event`. Ein Feld ohne Wert fehlt (`nil`).

| Name | Wann | Felder |
|---|---|---|
| `turn_start` | bevor der Spieler in einem Spielzug befiehlt; das erste Mal vor Spielzug 1 | `turn` |
| `battle_start` | vor einem Kampf, auch zwischen zwei anderen Reichen | `turn`, `place`, `attacker`, `defender` |
| `battle_round` | für jede Runde eines Kampfes, höchstens 30. Sie kommen nacheinander, wenn der Kampf vorbei ist | dieselben und `round` |
| `goal_reached` | ein Ziel der Kampagne wurde erreicht | `turn`, `goal` |
| `turn_end` | nach dem Spielzug, wenn die Ziele geprüft sind | `turn` |

- `place` fehlt, wenn der Stern keiner deiner `places` ist. `attacker` und `defender` fehlen bei Monstern, bei den Invasoren und bei Reichen, die du nicht benannt
  hast.
- **Während eines Kampfes** ändern sich nur Schalter und Zähler sofort. Jeder andere Befehl wartet bis zum Ende des Spielzugs und wird ausgeführt, bevor die Ziele
  geprüft werden. Wie ein Kampf ausgeht, kann ein Skript nicht ändern.
- Was dein eigener Befehl auslöst, wird dir nicht gemeldet: Ein Ziel, das du mit `act.end_goal` beendest, bringt kein `goal_reached`.
- Zwei weitere werden nicht gemeldet: Ein Ziel, das eine Antwort in einem Gespräch beendet hat, bringt kein `goal_reached`, und
  der erste Spielzug, nachdem der Spieler nach dem Sieg weiterspielen wollte, bringt kein `turn_start`.
- Haben die Kämpfe eines Spielzugs die Hälfte dessen verbraucht, was ein Skript pro Spielzug tun darf, werden keine weiteren gemeldet. So bleibt genug für das Ende
  des Spielzugs.

## Was ein Skript fragen kann

`who` und `whom` sind die ids von Reichen auf dieser Karte, `place` ist einer ihrer Orte, die anderen Namen stehen in `campaign.json`. Die Nummern von Gebäuden,
Technologien und Anführern sind dieselben wie in den Bedingungen und Wirkungen. Ein falscher Name ist ein Fehler und beendet das Skript.

| Frage | Antwort |
|---|---|
| `game.turn()` | die Nummer des Spielzugs, ab 1 |
| `game.map()` | die id der Karte, die gespielt wird |
| `game.difficulty()` | `"easy"` (leicht), `"normal"` oder `"hard"` (schwer) |
| `game.flag(variable)` | ein Schalter: `true` oder `false` |
| `game.counter(variable)` | ein Zähler: eine ganze Zahl |
| `game.goal_state(goal)` | `"open"` (offen), `"reached"` (erreicht) oder `"failed"` (verfehlt); `"failed"` auch dann, wenn das Ziel durch die Wahl am Start wegfällt |
| `game.eliminated(who)` | ob das Reich ausgeschieden ist |
| `game.treasury(who)` | Geld in der Kasse (BC, im deutschen Spiel MC), unter 0 bei Schulden |
| `game.income(who)` | Geld pro Spielzug |
| `game.colonies(who)` | wie viele Kolonien; Außenposten zählen nicht |
| `game.population(who)` | die Bevölkerung aller Kolonien, in Einheiten |
| `game.systems(who)` | wie viele Sterne unter seiner Kontrolle sind |
| `game.fleet_strength(who)` | die Größe seiner Flotte, wie sie die Verlaufskurve zählt: 20 für den kleinsten Rumpf, für jeden größeren doppelt so viel |
| `game.owns_star(who, place)` | ob der Stern unter seiner Kontrolle ist |
| `game.explored(who, place)` | ob es den Stern gesehen hat |
| `game.ships_at(who, place)` | wie viele seiner Schiffe dort im Orbit sind |
| `game.buildings(who, number)` | wie viele seiner Kolonien dieses Gebäude haben |
| `game.has_technology(who, number)` | ob es die Technologie kennt |
| `game.has_leader(who, number)` | ob der Anführer in seinem Dienst steht |
| `game.in_contact(who, whom)` | ob sich die beiden kennen |
| `game.at_war(who, whom)` | ob sie im Krieg sind |
| `game.treaty(who, whom)` | `"alliance"` (Bündnis), `"non_aggression"` (Nichtangriff), `"trade"` (Handel), `"research"` (Forschung) oder `"none"` (keiner): der erste davon, den sie haben |

## Was ein Skript befehlen kann

Ein Befehl gibt `true` zurück, oder `false` und einen Grund, wenn das Spiel ihn gerade ablehnt, zum Beispiel ein Geschenk an ein Reich, das es nicht mehr gibt.
`false` ist kein Fehler, dein Skript läuft weiter.

| Befehl | Was er tut |
|---|---|
| `act.message(text)` | zeigt einen Text der Kampagne, genannt mit seinem Schlüssel; davor stehen "Kampagne" und dein Titel |
| `act.show_goal(goal)` | zeigt ein verborgenes Ziel |
| `act.end_goal(goal, state)` | beendet ein Ziel als `"reached"` (erreicht) oder `"failed"` (verfehlt); was bei dem Ziel in `then` steht, geschieht nur, wenn es erreicht wird |
| `act.set_flag(variable, value)` | stellt einen Schalter auf `true` oder `false` |
| `act.add(variable, amount)` | zählt zu einem Zähler dazu oder davon ab; er bleibt in seinen Grenzen |
| `act.end_map(outcome)` | beendet die Karte: `"won"` (gewonnen), `"lost"` (verloren) oder ein Ergebnis, für das die Karte einen Weg (link) hat, der nach keinem Schalter (flag) und keinem Zähler (counter) fragt. Der letzte Befehl einer Funktion, und nicht vor dem Ende des ersten Spielzugs |
| `act.give_money(who, amount)` | gibt Geld oder nimmt es, nie unter 0 |
| `act.give_technology(who, number)` | schenkt eine Technologie |
| `act.give_leader(who, number)` | ein Anführer, den niemand hat, tritt kostenlos in seinen Dienst. Es muss einen Platz für einen Anführer dieser Art geben. Bei Erfolg endet die Sperre für diesen Anführer auf der Karte |
| `act.give_building(who, place, number)` | schenkt seiner größten Kolonie an diesem Ort ein Gebäude |
| `act.reveal_star(who, place)` | es hat den Stern von jetzt an gesehen |
| `act.set_treaty(who, whom, treaty)` | setzt den Vertrag der beiden: die fünf Wörter von `game.treaty`. `"none"` beendet auch Handel und Forschung |
| `act.lock_treaty(who, whom, turns)` | niemand kann ihren Vertrag oder Krieg beenden, 1 bis 1000 Spielzüge lang. In dieser Zeit schickt keines der beiden Reiche eine Flotte zum heimlich geplanten Angriff auf das andere oder tritt ihm einen Stern für Frieden ab |
| `act.declare_war(who, whom)` | sie sind im Krieg |
| `act.change_relation(who, whom, amount)` | ändert, was die beiden voneinander halten, von -100 bis 100 |

Schiffe, Kolonien und Schiffsgruppen gehören nicht zu den Befehlen. Lass das Skript einen Schalter stellen und ein Ereignis in `campaign.json` den Rest tun.

## Was von Lua selbst da ist

`assert error ipairs next pairs pcall xpcall select type tostring tonumber rawequal rawget rawset rawlen getmetatable setmetatable print` und das meiste aus
`string`, `table`, `utf8` und `math`. `print` schreibt in die ausführliche Logdatei ([unten](#wenn-etwas-nicht-klappt)).

- Es gibt **kein** `require`, `load`, `io`, `os`, `debug`, keine Coroutinen und keine Zufallszahlen. Ein Skript kommt an keine Datei, kein Netzwerk und kein anderes
  Programm.
- An das Spiel gehen **nur ganze Zahlen**. Teile mit `//`: `7 // 2` ist 3. `7 / 2` ist 3.5 und wird abgelehnt, ebenso `6 / 2`, denn das ist 3.0.
- Potenzen gehen nur mit ganzen Hochzahlen, und `sin`, `exp` und `log` fehlen: Sie sind nicht auf jedem Computer gleich.

## Grenzen

Sie liegen weit über dem, was eine Geschichte braucht. Ein Skript von 19 KB mit 65 Schritten nutzt ein Zwanzigstel dessen, was ein Aufruf darf.

| Was | Grenze |
|---|---|
| die Datei | 64 KiB, UTF-8. Kommentare in jeder Sprache |
| Arbeit eines Aufrufs; eines Spielzugs | 2 Millionen Schritte von Lua; 10 Millionen |
| Speicher eines Aufrufs | 16 MiB |
| Befehle eines Aufrufs; eines Spielzugs | 64; 256 |
| Texte eines Aufrufs; eines Spielzugs | 4; 8. Mehr in einem Aufruf ist ein Fehler, mehr in einem Spielzug ergibt `false` |

## In einem Mod: mehrere Dateien

Das gilt für das Skript eines **Mods** ([`package.md`](package.md) "Script", englisch), ab OpenMOO2 0.176. Das Skript einer Kampagne ist eine einzige Datei.

Ein langes Skript liest sich leichter in mehreren Dateien. Lege sie in den Ordner `script/lib`. `use("debts")` führt `script/lib/debts.lua` aus und gibt dir, was diese Datei zurückgibt. `script/main.lua` und
`script/window.lua` können sich eine Datei teilen. Dieser ganze Mod aus fünf Dateien läuft so, wie er hier steht: Wer Schulden hat, bekommt einmal einen Kredit, und die Seite des Mods sagt, wann.

`mod.json`:

```json
{
  "format": "openmoo2-mod",
  "format_version": "1.0",
  "package": {
    "id": "your-name.bank", "version": "1.0.0", "title": "title",
    "authors": [{ "name": "Your Name" }], "licence": "CC0-1.0",
    "languages": ["de"], "default_language": "de",
    "needs_game": "0.176.0"
  },
  "variables": [{ "id": "debt", "type": "counter", "min": 0, "max": 50, "each_empire": true }]
}
```

`text/de.json`:

```json
{
  "title": "Die Bank",
  "loan": "Die Bank leiht dir 200 {money}.",
  "debt.text": "Nach {1} Spielzügen Schulden leiht dir die Bank Geld."
}
```

Und das Skript:

```lua
-- script/lib/debts.lua
local debts = { most = 3 }           -- so viele Spielzüge Schulden, dann hilft die Bank
function debts.name(who)
  return "debt_" .. who
end
return debts                         -- ohne diese Zeile gibt use() nur nil
```

```lua
-- script/main.lua
local debts = use("debts")
on("turn_end", function(event)
  for who = 1, game.empires() do
    local name = debts.name(who)
    if game.treasury(who) < 0 then
      act.add(name, 1)
      if game.counter(name) + 1 == debts.most then
        act.give_money(who, 200)
        act.tell(who, "loan")
      end
    end
  end
end)
```

```lua
-- script/window.lua
local debts = use("debts")
on("page", function(event)
  page.text("debt.text")
  page.number(debts.most)
end)
```

- **Jede Datei läuft einmal** in einem Moment, beim ersten `use`. Alle, die danach fragen, bekommen dieselbe Tabelle: Was einer darin ändert, sehen die anderen. Im nächsten Moment beginnen alle Dateien neu, wie das Skript selbst.
- **`use` geht überall:** oben in einer Datei, in einer Funktion und in einer Datei von `lib`. Eine Datei, die erst in einer Funktion gelesen wird, kann `on` nicht mehr aufrufen.
- **Nur Namen, kein Pfad:** Kleinbuchstaben, Ziffern und `_`, zuerst ein Buchstabe, höchstens 40 Zeichen, ohne `script/lib/` und `.lua`. Eine Datei außerhalb deines Mods lässt sich nicht lesen.
- **Schreibe `local`:** Ein Name ohne `local` gehört allen Dateien gemeinsam.
- **Eine gemeinsame Datei hat das, was das Skript hat, das nach ihr fragt.** In `window.lua` weiß sie, was der Spieler weiß, und kann auf die Seite schreiben, in `main.lua` sieht sie das ganze Spiel und kann Befehle geben.
- **Grenzen:** 16 Dateien. `main.lua` hat mit allen Dateien von `lib` zusammen höchstens 64 KiB, `window.lua` mit ihnen ebenso. Eine Datei zu lesen kostet vier Schritte für jedes Byte, wie bei `main.lua`: Eine Datei, nach der niemand fragt, kostet nichts.
- **Fehler:** Eine Datei, die es nicht gibt, und zwei Dateien, die einander beim Lesen brauchen, sind ein Fehler, der das Skript beendet. `openmoo2-tool mod check` nennt Datei und Zeile (`script/lib/debts.lua, line 3`) und sagt dir, zu
  welchen Dateien seine Probe nie gekommen ist.
- **Das Ja des Spielers** gilt für alle Dateien zusammen: Hat sich eine geändert, wird er wieder gefragt. Der Spielstand enthält sie alle.
- **Sie brauchen OpenMOO2 0.176.0.** Schreibe `"needs_game": "0.176.0"` in `mod.json`. Eine ältere Version lehnt eine `.ommod` mit solchen Dateien ab, bevor sie diese Zeile liest, und sagt nur, dass `script/lib/debts.lua` nicht in das Paket gehört.
  Nenne die Version deshalb auch dort, wo du deinen Mod anbietest. Einen Spielstand mit so einem Skript spielt eine ältere Version ohne das Skript weiter.

## Wenn etwas nicht klappt

- Zuerst `openmoo2-tool campaign check`.
- In der Logdatei des Programms (`openmoo2.log`) steht der Fehler mit seiner Zeile (`main.lua:12:`). Der Grund jedes abgelehnten Befehls und was `print` schreibt, stehen nur in der ausführlichen: Starte mit `--log-file campaign.log`.
- **Du änderst das Skript, während jemand mitten in deiner Kampagne ist:** Der Spielstand läuft mit dem Skript weiter, mit dem er begonnen hat. Das neue gilt ab
  dem nächsten Start.
- **Ein Spielstand aus einer anderen Version des Programms:** Zählt sie die Arbeit eines Skripts anders, geht das Spiel ohne das Skript weiter und sagt das.

## Was der Spieler sieht

Bevor ein Skript zum ersten Mal läuft, wird der Spieler gefragt. Die Frage kommt wieder, wenn sich der Text des Skripts geändert hat. Das Ja gilt für genau diesen
Text, in welcher Kampagne er auch steht. Startest du deinen eigenen Ordner mit `--campaign`, gibt es keine Frage: Das ist dein Ja. **Die Kampagne von jemand anderem gehört in
den Ordner `campaigns`,** dort fragt das Spiel.

Was dahintersteckt: [`docs/design/scripting.md`](../design/scripting.md) (englisch).
