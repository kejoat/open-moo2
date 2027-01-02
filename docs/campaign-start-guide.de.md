# Für Autoren von Kampagnen: was der Spieler wählt, am Anfang und in der Geschichte

[English](campaign-start-guide.md)

Eine Kampagne kann alles festlegen, einiges offen lassen oder so frei sein wie ein normales neues Spiel. Diese Seite zeigt die Formen und Beispiele; die Gründe
stehen in [`design/campaign-start.md`](design/campaign-start.md), der Rest des Formats in [`design/campaign.md`](design/campaign.md) (beide englisch). Zum Abschreiben:
[`three-ways`](design/campaign-format/three-ways/campaign.json); für eine Geschichte, die sich verzweigt: [`three-endings`](design/campaign-format/three-endings/campaign.json); für Ziele, die Kämpfe, Verluste und Hunger zählen (Abschnitt 9): [`the-count`](design/campaign-format/the-count/campaign.json); für Leute, die in den Räumen des Spiels sprechen (Abschnitt 10): [`the-visitors`](design/campaign-format/the-visitors/campaign.json); für Karten, in die Geld, Technologien und Anführer mitkommen (Abschnitt 13) und in denen die Forschung Grenzen hat (Abschnitt 14): [`the-caravan`](design/campaign-format/the-caravan/campaign.json). **Deine erste Kampagne?** Beginne mit [`campaign-first.de.md`](campaign-first.de.md).

**Ausprobieren:** Leg den Ordner deiner Kampagne in den Ordner `campaigns` neben deinen Spielständen, oder starte sie mit `openmoo2 --campaign ORDNER`. Als eine Datei zum Weitergeben: Abschnitt 15. Einen Fehler nennt das Programm mit Datei, Zeile und Wert, in
der Sprache des Spiels, Deutsch oder Englisch; es geht erst weiter, wenn keiner mehr da ist. `openmoo2-tool campaign check ORDNER --language de` sagt dasselbe und ändert nichts;
`campaign format` schreibt deine Dateien außerdem ordentlich ([`tools/campaign.md`](tools/campaign.md), englisch). Drei Fehler sieht erst das Spiel mit seinen Daten: einen Sternnamen, der
zu breit ist, eine Seite der Anleitung, die zu lang für ihr Fenster ist, und einen Stern, den es in der Galaxie nicht gibt. Welche Zahl welches Volk ist: `openmoo2-tool campaign numbers race`.
Im Kampagnen-Editor zeigt **Prüfen** (oder F7) alle Fehler und Lücken auf einmal und führt an die Stelle, an der du sie änderst; was nur in deinen Dateien geht, steht dort mit Datei und Zeile. **F6** zeigt alle Texte mit zwei Sprachen nebeneinander und schreibt sie als Tabelle für jemanden, der für dich übersetzt.
Was Ziele und Ereignisse nicht sagen können, kann ein Skript: [`modding/scripts.de.md`](modding/scripts.de.md).

## 1. Fest, einige, frei

Jede Option schreibst du auf eine dieser Arten:

| Du schreibst | Der Spieler |
|---|---|
| `"size": 1` | kann sie nicht ändern; dort steht "Von der Kampagne festgelegt" |
| `"size": [1, 2]` | wählt zwischen diesen; mit dem ersten Wert beginnt das Fenster |
| `"players": { "from": 3, "to": 6, "begins_with": 4 }` | wählt eine Zahl, oder "?" für eine ausgeloste |
| `"players": { "from": 3, "to": 6, "drawn": true }` | kann nicht wählen: Die Zahl wird ausgelost, und niemand erfährt sie |
| `"size": "ask"` | ist so frei wie in einem normalen neuen Spiel |

Ein Fenster, in dem nichts offen ist, wird ausgelassen. Mit `"screens": "new_game"` in `player` erscheinen alle.

**Ein Wert der ersten Karte, der nicht für jedes Volk** (oder jede andere Antwort) **gleich ist,** lässt sich nicht zeigen, bevor das Volk gewählt ist. Auf der Seite mit den Optionen steht dann "Hängt von
deiner übrigen Auswahl ab" statt "Von der Kampagne festgelegt".

## 2. Wo die Optionen stehen

```json
"player": { "race": [2, 4, 9, "own"], "ruler": "ask", "banner": "ask" },
"difficulty": { "levels": ["easy", "normal"] },
"rules": { "preset": "recommended", "open": ["opt.galaxy.no_wormholes"] },
"choices": { "size": [0, 1], "players": { "from": 3, "to": 5 }, "tactical_combat": "ask" }
```

| Feld | Werte |
|---|---|
| `player.race` | 0 bis 12, `"own"` für ein eigenes Volk des Spielers |
| `player.ruler` | der Name eines Textes, `"ask"`, oder nichts: einer der Namen des Volks |
| `player.banner` | 0 bis 7 |
| `difficulty.levels` | welche von `easy` (leicht), `normal` und `hard` (schwer) die Liste anbietet |
| `difficulty.game_levels` | welche der fünf Stufen des Spiels jede davon ist, oder `"ask"`: Der Spieler nimmt selbst eine der fünf |
| `rules.open` | die ids der Regeln, die der Spieler umschalten darf ([`design/rule-options.md`](design/rule-options.md), englisch), oder `"ask"` für alle. Was ein eigenes Volk kosten darf, gehört nie dazu: Das sagt `own_race`. Eine Stufe einer Einstellung der Galaxie öffnet auch ihre anderen Stufen. Die Hälfte und drei Viertel der Sterne musst du nennen (`opt.galaxy.half_stars` oder `opt.galaxy.three_quarter_stars`), denn dann haben weniger Reiche Platz |
| `choices.size` | 0 klein bis 3 riesig |
| `choices.age` | 0 mineralreich, 1 mittel, 2 organisch reich |
| `choices.players` | 2 bis 13, der Spieler mitgezählt |
| `choices.tech_level` | 0 vor dem Warpantrieb, 1 mittel, 2 fortgeschritten |
| `choices.tactical_combat`, `random_events`, `invaders` | `true`, `false` |

**Was du offen lässt, muss zusammenpassen, egal was der Spieler nimmt:**

- Zwei Regeln, die sich ausschließen (weniger und mehr Planeten), sind ein Fehler, sobald `open` da ist. Nimm eine mit einem Minus weg: `"options": ["-opt..."]`.
- Die Reiche jeder Karte müssen mit jeder Regel Platz haben, die offen sein kann. Brauchen zehn Reiche `opt.galaxy.half_more_stars`, dann öffne die Zahl der Sterne nicht.
- `opt.galaxy.shape_16_9`, `opt.galaxy.shape_21_9` und `opt.galaxy.shape_32_9` gehören zusammen: Eine davon in `open` öffnet die Form der Galaxie. Mit `"ask"` ist sie auch offen, außer eine Karte hat eigene Sterne.

**Eine Karte übernimmt die Antwort** mit `"as_chosen"`. Was sie nicht übernimmt, bleibt, wie du es dort schreibst:

```json
"galaxy": { "source": "generated", "seed": "random", "size": "as_chosen", "age": 1 },
"game": { "tactical_combat": "as_chosen" },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer", "race": 9, "instead": 4 }],
"others": "as_chosen"
```

- **`others`** fügt Reiche ohne Namen hinzu, bis es so viele sind wie gewählt oder wie du schreibst: `"others": 5`. Kein Ziel kann von ihnen sprechen.
- **`instead`** ist das Volk des Gegners, wenn der Spieler das erste selbst genommen hat. Die Prüfung sagt, wo du es brauchst.

## 3. Ein eigenes Volk des Spielers

```json
"player": {
  "race": ["own", 2],
  "own_race": { "picks": 6, "give_back": 4, "closed": [{ "pick": 17 }, { "pick": 3, "options": [3] }], "pictures": [1, 4, 6] }
}
```

`picks` ist, wie viele Picks es kosten darf, `give_back`, wie viele seine Schwächen zurückgeben dürfen (ohne Angabe je 10, höchstens 50). Beides gilt für das ganze Volk, auch für das, was das Volk des Bildes mitbringt. Lass Platz für eine Regierung: Passt kein Volk, bleibt der Knopf für ein eigenes dunkel, und eine Kampagne, die sonst nichts anbietet, beginnt nicht. `closed` sperrt Eigenschaften:

| `pick` | Was es ist | `options` |
|---|---|---|
| 0 | die Regierung | 0 bis 3, wie sie im Fenster von oben stehen |
| 1 bis 9 | die Gruppen: Wachstum, Nahrung, Industrie, Forschung, Geld, Verteidigung und Angriff der Schiffe, Bodentruppen, Spione | 1 bis 3, von oben; ohne `options` die ganze Gruppe |
| 10 bis 14 | die Fähigkeiten, von oben | keine |
| 15 | die Heimat | 1 reich, -1 arm |
| 16 bis 30 | die Fähigkeiten hinter den beiden Heimaten | keine |

## 4. Ein anderer Weg für jedes Volk

Zwei Bedingungen fragen nach dem, was gewählt wurde. Sie dürfen überall stehen, wo eine Bedingung steht, auch in `all`, `any` und `not`.

```json
{ "is": "chosen", "option": "race", "one_of": [2, 5] }
{ "is": "race_pick", "pick": 4, "options": [2, 3] }
```

Die erste fragt auch nach `banner`, `game_level`, `size`, `age`, `players`, `tech_level`, `tactical_combat`, `random_events` und `invaders`. Ein eigenes Volk ist `"own"`, nicht
das Volk seines Bildes.

| Du willst | Du schreibst |
|---|---|
| einen anderen Anfang | `"start": [{ "when": {...}, "to": "shelter" }, { "to": "market" }]`; der letzte hat kein `when` |
| einen anderen Weg nach einer Karte | `"links": [{ "on": "won", "when": {...}, "to": "b" }, { "on": "won", "to": "a" }]` |
| eine Seite der Einleitung oder des Endes | `{ "when": {...}, "text": "home.shelter" }` |
| ein Ziel, eine Niederlage oder ein Ereignis | `"only_if": {...}` neben ihrem `when` |

**Jedes Volk braucht einen Weg zu einem Ende,** und auf jeder Karte, zu der es kommt, etwas, das sie gewinnt: ein nötiges Ziel, ein Ereignis oder ein Ziel mit `end_map`, oder den gewöhnlichen Sieg des Spiels. Die Prüfung geht die
Kampagne einmal für jedes Volk durch. Sie nennt die Station, an der eines nicht weiterkommt, und ein nötiges Ziel, das für ein Volk da ist, aber nie erreichbar ist (ein `when`, das nach einem anderen Volk fragt). Was von
Eigenschaften, vom Schwierigkeitsgrad oder von einer anderen Antwort abhängt, kann sie nicht wissen: Dann warnt sie nur, und das Programm sieht noch einmal nach, wenn der Spieler gewählt hat. Ist eine Karte, die noch kommt, mit diesen
Antworten nicht zu gewinnen, sagt es ein Fenster, und der Spieler geht zurück zum Volk; `--campaign-choices` endet mit demselben Satz.

## 5. Eine Geschichte, die sich verzweigt

Zwischen zwei Karten kann die Geschichte ohne Karte weitergehen. Das tun zwei Arten von Stationen, die Folge (`sequence`) und die Entscheidung (`choice`):

```json
{
  "id": "letter", "kind": "sequence", "title": "letter.title",
  "steps": [{ "show": "text", "text": "letter.one" }, { "show": "text", "when": {...}, "text": "letter.two" }],
  "then": [{ "do": "add", "variable": "trust", "value": 1 }],
  "links": [{ "when": { "is": "counter", "variable": "trust", "at_least": 5 }, "to": "harbour" }, { "to": "tower" }]
},
{
  "id": "crossing", "kind": "choice", "title": "crossing.title", "text": "crossing.text",
  "options": [
    { "id": "share", "text": "crossing.share", "then": [{ "do": "add", "variable": "trust", "value": 3 }], "to": "letter" },
    { "id": "build", "text": "crossing.build", "needs": { "is": "flag", "variable": "full_chest" },
      "needs_text": "crossing.build.closed", "to": "storm" }
  ]
}
```

| Du willst | Du schreibst |
|---|---|
| dir etwas merken | `"variables"` oben in der Datei: `{ "id": "beaten", "type": "flag" }` ist ein Schalter, ja oder nein, `{ "id": "trust", "type": "counter", "min": 0, "max": 10, "start": 1 }` ein Zähler |
| es auf einer Karte ändern | `then` eines Ziels oder Ereignisses: `{ "do": "set_flag", "variable": "beaten", "value": true }` oder `{ "do": "add", "variable": "trust", "value": -2 }` |
| es zwischen zwei Karten ändern | dasselbe in `then` einer Folge oder einer Möglichkeit. Mehr geht dort nicht; Schiffe und Geld kommen mit `at_start` der nächsten Karte |
| dass der Spieler eine Zahl sieht | `"show": "count.trust"` im Zähler: der Text mit seinem Namen. Er steht neben der Karte (breites Fenster) und im Fenster der Ziele. Mit `"bar": true` steht ein Balken neben der Zahl, voll bei `max`, das über 0 sein muss; unter 0 geht er nach links |
| einen Weg, der davon abhängt | `when` eines Weges, mit `flag`, `counter` oder `difficulty`, auch `chosen` und `race_pick`. **Der erste Weg, der passt, zählt, und der letzte hat kein `when`** |
| eine Seite, die davon abhängt | `when` einer Seite der Einleitung oder des Nachworts, oder eines Schritts |
| eine Möglichkeit, die nicht immer offen ist | `needs`, und `needs_text` sagt, warum sie verschlossen ist. Sie bleibt zu sehen, blass. Mindestens eine Möglichkeit hat kein `needs` |
| eine Niederlage, nach der es weitergeht | `{ "on": "lost", "to": "retreat" }`; ohne das versucht der Spieler die Karte noch einmal, und Schalter und Zähler, die die verlorene Karte geändert hat, sind wie vorher |

- **Was auf einer Karte geschah** (ein Krieg, eine volle Kasse, ein Ziel), danach kann kein Weg fragen: Lass dort ein Ziel oder ein Ereignis einen Schalter setzen.
- **Eine Entscheidung hat zwei bis sechs Möglichkeiten,** eine Folge bis zu 100 Schritte. Ein langer Text verteilt sich von selbst auf mehrere Seiten; eine Zeile `---` beginnt eine neue, wo du sie willst.
- **Die Geschichte kann vor der ersten Karte beginnen.** Ihre Texte können dann `{ruler}` und `{player_race}` nennen, aber keinen Ort und kein Reich: Es gibt noch keine Galaxie.
- **Nichts geht im Kreis:** Jeder Weg führt weiter, also hat jede Geschichte ein Ende. Vor einer Station, zu der niemand kommt, warnt die Prüfung.
- **Der Spieler darf an jeder Station aufhören** und macht dort später weiter; du musst nichts dafür tun. Eine Folge, die er mittendrin verlassen hat, wird wieder vom ersten Schritt an erzählt, und ihr `then` geschieht
  einmal, an ihrem Ende. Er kann auch an jeder Station, die er erreicht hat, neu beginnen, als neuer Lauf.
- **Um das Ende auszuprobieren, ohne den Anfang zu spielen,** spiel einmal bis dorthin. Dann wähle deine Kampagne in der Liste, drück **Stationen** und beginne an der Station, die du willst. Ein Lauf behält die Dateien, mit denen er begonnen wurde: Hast du deine
  Kampagne geändert, spielt der alte Lauf noch den alten Text. Beginne also einen neuen, um den neuen zu sehen.

## 6. Karten mit eigenen Sternen

Eine Karte mit `"seed": 4711` ist die Galaxie, die du gesehen hast, und deine Ziele nennen ihre Sterne. Darum können ihre Größe, ihr Alter, ihre Technologiestufe und die Zahl der Reiche nicht offen sein, auch keine Regel, die die Galaxie verändert.

**Das Volk darf offen sein,** aber drei der dreizehn, die mit reicher Heimat, die ohne Bedarf an Nahrung und die im Wasser lebenden, verschieben vielleicht auch andere Sterne und Planeten. Also:

1. Starte die Karte einmal mit jedem Volk und lass das Programm eine ausführliche Logdatei schreiben: `openmoo2 --campaign ORDNER --campaign-choices "race=5" --log-file campaign.log`.
2. Darin steht eine Zeile `campaign map ...: fingerprint 2-..., without the home planets 3-...`. Der Teil ab `3-` muss bei allen gleich sein. Wenn nicht, nimm einen anderen `seed`.
   Diese Zeile gibt es für **jede** Karte mit einem festen `seed`, zu der das Volk kommen kann, auch für die späteren: Das Programm erzeugt sie alle einmal, wenn die Kampagne beginnt.
3. Schreib diesen Teil in die Karte: `"fingerprint": "3-..."`. Das Programm bemerkt dann, wenn bei jemandem eine andere Galaxie entsteht, und sagt es vor der ersten Karte, nicht nach einem Sieg.

## 7. Ohne die Fenster

`--campaign-choices` beantwortet, was die Fenster fragen würden, zum Ausprobieren: `"race=9,size=1,players=4,tactical_combat=false"`. Es gibt auch `players=lot` (auslosen), `game_level=3`, `rule=+opt.galaxy.no_wormholes`
und für ein eigenes Volk `race=own,picture=4,picks=...` mit den 31 Zahlen, die ein Spielstand einer solchen Kampagne zeigt. Was du weglässt, ist so, wie die Fenster beginnen. Die Antworten gelten für diesen einen Start. Was die Fenster nicht wählen ließen, wird mit einem Satz abgelehnt: eine Stufe oder ein Wert,
den die Kampagne nicht hat, mehr Reiche, als in die erste Galaxie passen, ein eigenes Volk, das zu viel kostet oder zurückgibt, zwei Regeln, die sich ausschließen. Eine Stufe einer Einstellung der Galaxie tritt an die Stelle der vorigen.

## 8. Grenzen

| | Höchstens |
|---|---|
| Werte einer Liste, Wege von `start` | 14 |
| ids in `rules.open` | 200 |
| Reiche auf einer Karte | 13; die kleinste Galaxie fasst 8, mit weniger Sternen durch ihre Regeln nur 6 oder 3, mit mehr Sternen mehr |
| Möglichkeiten einer Entscheidung, Schritte einer Folge | 6, 100 |
| Szenen, Zeilen einer Szene, Antworten einer Szene, Zeilen einer Erwiderung | 200, 40, 6, 40 |
| Wirkungen aller Antworten, die eine Karte zeigen kann, zusammen | 2000 |
| dasselbe aller Karten und Folgen zusammen; eine Szene zählt bei jeder, die sie zeigt | 50000 |
| Bedingungen (`needs`) in den Antworten aller Karten und Folgen zusammen, ebenso gezählt | 100000 |
| Bedingungen in Bedingungen | 4 Ebenen |

Nach einem Schalter oder Zähler lässt sich in `start` und `only_if` noch nicht fragen: Darüber wird entschieden, wenn die Kampagne beginnt. Ein Ziel kann in seinem `when` danach fragen.

## 9. Was eine Karte zählt

Ein Ziel, eine Niederlage (`failures`) oder ein Ereignis kann nach dem fragen, was **seit dem Anfang dieser Karte** geschehen ist, oder nach dem, was jetzt da ist. Das Beispiel [`the-count`](design/campaign-format/the-count/campaign.json) benutzt das meiste davon.

| Bedingung | Felder (in Klammern: dürfen fehlen) | Stimmt, wenn |
|---|---|---|
| `battle_won`, `battle_lost`, `battle_fought` | `who`, (`whom`, `place`, `count`) | so viele Kämpfe gewonnen, verloren, geführt sind, gegen `whom`, bei `place` |
| `ships_lost`, `ships_destroyed` | `who`, (`whom`, `hull`, `count`) | so viele Schiffe verloren, zerstört sind; mit `hull` nur Kriegsschiffe dieser Klasse oder größer |
| `colonies_lost` | `who`, (`count`) | so viele Kolonien verloren sind |
| `thefts` | `who`, (`whom`, `count`) | `who` so viele Technologien gestohlen hat, von `whom` |
| `spies_lost`, `spies_caught` | `who`, (`count`) | so viele eigene Spione verloren, fremde gefangen sind |
| `hungry_turns` | `who`, (`count`) | in so vielen Spielzügen einer Kolonie Nahrung fehlte |
| `technologies` | `who`, `count`, (`"since": "start"`) | so viele bekannt sind; mit `since` nur die, die auf dieser Karte dazukamen |
| `ships`, `ships_moving` | `who`, (`count`; `ships` auch `hull`) | jetzt so viele Schiffe da sind, irgendwo oder unterwegs zwischen Sternen |
| `troops_at` | `who`, (`place`, `count`) | jetzt so viele Einheiten Bodentruppen da sind |
| `self_fed` | `who` | jetzt jede Kolonie die Nahrung erzeugt, die sie isst. Oft stimmt das schon im ersten Spielzug |
| `guard_gone` | `place` | jetzt kein Monster und kein Wächter bei dem Stern ist. Wo nie einer war, stimmt es sofort |

Fehlt `count`, heißt das 1. Es darf wie überall eine Zahl für jede Schwierigkeitsstufe sein.

- **Verglichen mit dem Anfang:** `colonies`, `population` und `owns_systems` nehmen `"of_start": 150` an der Stelle ihrer Zahl: so viel Prozent von dem, was am Anfang da war, nach `at_start`. `colonies` und `population` nehmen auch ein `place`.
  Um die Hälfte mehr sind 150; mit 100 oder weniger stimmt es sofort, und die Prüfung warnt. War am Anfang nichts da, ist eines verlangt.
- **Dieses Gebäude oder ein besseres:** `"number": [7, 8]`.
- **So viele davon:** `{ "some": [ ..., ..., ... ], "count": 2 }`.
- **"Kein Schiff verlieren":** `"when": { "not": { "is": "ships_lost", "who": "you" } }` mit `"hold_turns": 40`: in den ersten 40 Spielzügen. Ohne `hold_turns` ist es nach dem ersten Spielzug erreicht, denn bis dahin ist noch
  nichts verloren; die Prüfung warnt. Eine Zahl geht nie zurück, also ist so ein Ziel nicht mehr zu erreichen, sobald ein Schiff verloren ist. Der Spieler liest "in den ersten 40 Spielzügen", und nach dem Verlust
  "nicht mehr möglich". Ist es ein **nötiges** Ziel, dann lass die Karte verloren sein: dieselbe Bedingung ohne `not` in `failures`; die Prüfung warnt, wenn nichts die Karte beendet.
- **Der Spieler sieht die Zahlen:** "5 Schiffe zerstören (jetzt 2 von 5)" bei den Zielen, und wie nah eine Niederlage ist. Von einem anderen Reich ist nur der Satz zu sehen.

**Was zählt und was nicht:**

| | |
|---|---|
| Kampf | gleich, ob er von Hand geführt, vom Computer berechnet oder abgebrochen wird: Sein Ergebnis zählt, einmal. Für den Angreifer und für den Angegriffenen. Sind beide Seiten vernichtet oder trennen sie sich, hat niemand gewonnen: nur `battle_fought` |
| kein Kampf | ein Angriff auf eine Kolonie ohne Schiffe und ohne Basis, Jäger, Raketen oder Strahlen. Unbewaffnete Schiffe, die dort verloren gehen, zählen trotzdem |
| verlorenes Schiff | abgeschossen, erobert, unbewaffnet zurückgelassen, ohne einen Ort zur Flucht, unterwegs durch ein Ereignis verschwunden. Auch Kolonieschiffe, Außenpostenschiffe und Transporter |
| nicht verloren | verschrottet, aus Geldmangel verkauft, zum Umrüsten im Dock, bei einer Besiedlung oder Landung verbraucht, lebend geflohen, von deinen eigenen Wirkungen weggenommen, mit einem Reich verschwunden, das endet |
| zerstörtes Schiff | was ein Kampf der anderen Seite genommen hat: auch ein erobertes Schiff, und eines, das danach keinen Weg nach Hause findet. Monster und Invasoren zählen auch, solange kein `whom` da ist |
| verlorene Kolonie | erobert, durch Gedankenkontrolle oder einen Aufstand genommen, entvölkert durch Bomben, zerstört. Auch wenn ihr Stern explodiert. Nicht: in einem Vertrag abgegeben, ein System, das ein Computergegner in einem Kampf übergibt, von den eigenen Leuten verlassen. Ein Außenposten ist keine |
| Diebstahl | der wahre Dieb, auch wenn ein anderes Reich beschuldigt wird. Eine Sabotage ist keiner. Ein Ziel über die Diebstähle eines Gegners kann dem Spieler also mehr verraten als die Berichte |
| Spione | von Wachen oder einem Anführer gefangen; auch Wachen, die fremde Spione getötet haben. Nicht: Spione, die heimkehren |
| Spielzug mit Hunger | der Bericht des Spielzugs sagt, dass eine Kolonie aus Mangel an Nahrung hungert. Zwei hungernde Kolonien sind ein Spielzug. Fehlt so wenig, dass die Bevölkerung noch wächst, meldet das Spiel nichts, und nichts wird gezählt |

Eine Karte, auf der nichts danach fragt, zählt nicht mit.

Mehrere Leute an einem Computer: Jedes Reich hat eigene Zahlen, `who` nennt es.

## 10. Jemand spricht

In den Räumen des Spiels: auf einer Karte mit einem Ereignis, zwischen zwei Karten mit einem Schritt. Das Beispiel [`the-visitors`](design/campaign-format/the-visitors/campaign.json) benutzt jeden Raum.

**Eine Szene** ist ein Gespräch. Der Spieler hört zu, und er kann antworten, wenn sie `answers` hat (unten). Sie steht in der Liste `scenes` oben in der Datei, damit Karten und Folgen sie gemeinsam benutzen:

```json
"scenes": [
  {
    "id": "offer",
    "room": { "scene": "audience", "race": 5 },
    "talk": [
      { "by": "rival", "text": "offer.one" },
      { "by": { "leader": 12 }, "when": { "is": "flag", "variable": "met_before" }, "text": "offer.two" },
      { "by": { "name": "clerk.name" }, "text": "offer.three" }
    ]
  }
]
```

| Feld | Werte |
|---|---|
| `room` | `{ "scene": "audience", "race": 5 }`, `{ "scene": "news" }`, `{ "scene": "invaders" }`, `{ "scene": "council", "race": 9 }` (ohne `race` der leere Saal), `{ "scene": "leader", "leader": 12 }`; ohne `room`: das gewöhnliche Fenster |
| `talk` | 1 bis 40 Zeilen |
| `by` | die `id` eines Reichs der Karte (zu lesen ist der Name seines Volks), `{ "leader": 0 bis 66 }`, `{ "name": "ein.text" }` für jemanden, den du dir ausdenkst und der kein Porträt hat; ohne `by`: nur die Worte |
| `when` | die Zeile wird nur dann gesprochen; es fragt nach `flag`, `counter`, `difficulty`, `chosen`, `race_pick` |

| Du willst | Du schreibst |
|---|---|
| ein Gespräch mitten auf einer Karte | `{ "do": "scene", "scene": "offer" }` in `then` eines Ereignisses oder Ziels, oder in `at_start` |
| eines vor der Einleitung einer Karte | `"briefing": { "scene": "offer", "pages": [...] }`; `pages` darf dann fehlen. Die Seiten können davon abhängen, was geantwortet wurde; was die Karte später ändert, ändert sie nicht |
| eines zwischen zwei Karten | einen Schritt `{ "show": "scene", "scene": "offer" }` einer Folge |
| eine Zeile in einem Raum zwischen zwei Karten | einen Schritt `{ "show": "game_scene", "scene": "news", "by": { "name": "speaker.name" }, "text": "evening.news" }`, mit `race` oder `leader` wie in `room`. Schritte hintereinander im selben Raum sind ein Gespräch |
| einen Film des Spiels | einen Schritt `{ "show": "game_video", "clip": "defeat", "text": "after.it" }`; `text` kommt danach in einem Fenster und darf fehlen |

**Die Filme:** `intro`, `victory`, `council_victory`, `invaders_beaten`, `defeat` füllen das Fenster; `invaders_attack`, `invaders_home`, `colony_devoured`, `planet_destroyed`, `guardian_beaten` stehen in einem kleinen Rahmen über der Karte (vor der ersten Karte gibt es keine, darum füllen auch sie dort das Fenster).

- **Wann es auf einer Karte kommt:** am Ende des Spielzugs, nach den Nachrichten und allen Meldungen und vor der Wahl der Forschung, in der Reihenfolge der Ereignisse. Am Anfang einer Karte: nach der Einleitung und den Zielen.
  Schalter und Zähler in `when` sind die vom Ende des Spielzugs, auch wenn ein späteres Ereignis desselben Spielzugs sie geändert hat.
- **Ein Gespräch, das wartet, steht im Spielstand.** Wer mittendrin speichert, hört es noch einmal von der ersten Zeile an; wer es gehört oder verlassen hat, nicht. Solange eine Szene noch wartet, kommt sie kein zweites Mal.
- **Jede Taste und ein Klick blättern weiter,** Escape verlässt das Gespräch, zwischen zwei Karten die ganze Folge. Ihr `then` geschieht trotzdem. Kommt noch eine Frage, führt Escape zu dieser Frage.
- **Zwischen zwei Karten kann kein Reich sprechen,** denn es gibt keines: Nimm einen Namen oder einen Anführer. Die Prüfung sagt das, und auch, wenn ein Reich aus `by` nicht auf der Karte ist, die die Szene zeigt.
- **Ein Reich, das es nicht mehr gibt, kann noch sprechen:** seine letzten Worte zum Beispiel. Ein Gespräch mit einer Frage entfällt, wenn alle Reiche, die darin sprechen, vernichtet sind.
- **Lange Texte** verteilen sich von selbst auf mehrere Seiten; ein Raum hat Platz für vier Zeilen, die Zeile mit dem Namen eingeschlossen. Eine Zeile `---` beginnt eine neue Seite. Kurze Sätze sehen am besten aus.
- **Bilder, Filme, Musik** kommen aus den Spieldaten des Spielers. Fehlt ein Raum oder ist er beschädigt, stehen seine Worte im gewöhnlichen Fenster, und der Spieler liest einmal, warum. Ein Film, der fehlt, wird ausgelassen, sein Text bleibt. Die Geschichte geht in jedem Fall weiter.
- **Ein Name** in `by` sollte in eine Zeile passen, etwa 35 Buchstaben. Ein längerer steht vor den Worten statt darüber; die ausführliche Logdatei ([`logging.md`](logging.md), englisch) sagt, welcher es ist.

### Der Spieler antwortet

```json
"answers": [
  { "id": "why", "text": "offer.why", "reply": [{ "by": "rival", "text": "offer.because" }], "again": true },
  { "id": "yes", "text": "offer.yes", "reply": [{ "by": "rival", "text": "offer.thanks" }],
    "then": [{ "do": "set_treaty", "who": "you", "whom": "rival", "treaty": "trade" }] },
  { "id": "price", "text": "offer.price", "needs": { "is": "treasury", "who": "you", "at_least": 200 }, "needs_text": "offer.poor", "to": "offer_price" }
]
```

| Feld einer Antwort | Was es tut |
|---|---|
| `id`, `text` | ihr Name, und was der Spieler sagt; 1 bis 6 Antworten |
| `needs` | eine Bedingung; solange sie nicht stimmt, ist die Antwort blass und nicht wählbar. `needs_text` sagt, warum |
| `reply` | Zeilen wie in `talk`, die nach der Antwort gesprochen werden |
| `then` | Wirkungen wie bei einem Ereignis. Sie geschehen sofort, nicht erst am Ende des Spielzugs; was sie melden, kommt nach dem Gespräch |
| `"again": true` | nach der Erwiderung kommt die Frage noch einmal, ohne diese Antwort |
| `to` | das Gespräch geht mit dieser Szene weiter. Sie muss in der Liste `scenes` **weiter unten** stehen, ebenso eine Szene, die `then` zeigt: Jedes Gespräch endet |

- **Eine Antwort darf weder `needs` noch `again` haben,** damit der Spieler immer ein Ende findet. Die Prüfung sagt es, wenn es keine gibt.
- **Die letzte Zeile des Gesprächs ist die Frage:** Sie steht über den Antworten.
- **Auf einer Karte** kann `needs` nach allem fragen, wonach ein Ziel fragen kann. **Zwischen zwei Karten** nur nach `flag`, `counter`, `difficulty`, `chosen`, `race_pick`, und `then` hat nur `set_flag` und `add`; was danach erzählt wird, kann davon abhängen.
- **Der Spielzug endet erst, wenn der Spieler geantwortet hat.** Mit Escape oder dem Knopf unten im Fenster kann er sich vorher die Karte ansehen; beendet er den Spielzug, kommt die Frage wieder. Vor der Einleitung, und wenn die Karte zu Ende ist, muss er antworten; zwischen zwei Karten fragt Escape, ob er die Kampagne verlassen will.
- **Ein Ziel, das eine Antwort erfüllt,** zählt wie immer am Ende des Spielzugs. `end_map` beendet die Karte nach dem Gespräch. Auf einer Karte, die schon gewonnen ist, tut es nichts; setz einen Schalter und lass die Wege danach fragen.
- **Ohne einen Spieler** (`--turns`) zählt die erste Antwort, die möglich ist und kein `again` hat.

### Später, und wenn er selbst fragt

| Bedingung | Felder | Stimmt, wenn |
|---|---|---|
| `after` | `turns`, und eines von `event`, `goal`, `scene` | das Ereignis geschehen, das Ziel erreicht oder die Szene gezeigt ist und das mindestens so viele Spielzüge her ist. Was nie war, stimmt nie |
| `asked_for` | `who` (das Reich des Spielers), `whom` | der Spieler in dem Spielzug, der endet, ein Gespräch mit diesem Reich begonnen hat |

Lass `asked_for` nie allein stehen: Wer mit niemandem spricht, bekäme das Ereignis nie zu sehen. `{ "any": [ { "is": "asked_for", ... }, { "is": "turn_reached", "turn": 20 } ] }` bringt es in jedem Fall; die Prüfung warnt.

### Das Datum einer Karte

Mit `"date": 41200` beginnt eine Karte bei Sternzeit 4120,0 statt 3500,0 (10000 bis 90000). **Das ändert nur, was der Spieler sieht:** `turn_reached` und `until_turn` zählen weiter die Spielzüge der Karte. `{date}` in einem Text ist das Datum dieses Augenblicks;
nach einer Karte ist es das ihres Endes, und vor der ersten Karte gibt es keines.

### Weiterspielen

Um es zu erlauben, musst du nichts schreiben. Ist das letzte nötige Ziel erreicht und ein freiwilliges, das der Spieler sieht, noch offen, fragt das Spiel, ob er mit der Geschichte weitermacht oder auf dieser Karte weiterspielt. Der Sieg ist dann sicher: Keine Niederlage nimmt ihn weg, und für Silber und die Punkte für einen schnellen
Sieg zählt der Spielzug des Sieges. Mit der Taste O macht er mit der Geschichte weiter, oder wenn nichts mehr zu erreichen ist. Eine Karte, deren Anleitung bis zum Ende geht, fragt nicht.

**Du entscheidest, ob er das darf.** `"play_on": false` oben in der Datei (neben `start`) nimmt die Frage auf jeder Karte weg: Nach dem Sieg geht die Geschichte gleich weiter. Dieselbe Zeile in einer Karte gilt nur für diese, was auch immer oben steht; `"play_on": true` erlaubt es also auf einer einzelnen. Ohne die Zeile ist es erlaubt.
Im Kampagnen-Editor ist es die Lampe **Bleiben nach dem Sieg**, auf der Seite der Kampagne und auf der jeder Karte.

## 11. Felder der übrigen Bedingungen und Wirkungen

`who` und `whom` sind die ids von Reichen der Karte, `place` ist einer ihrer Orte. Eine Zahl darf für jede Schwierigkeitsstufe eine eigene sein (`{"easy": 1, "normal": 2, "hard": 3}`). In Klammern: darf fehlen.

| Bedingung | Felder | Stimmt, wenn |
|---|---|---|
| `turn_reached` | `turn` | es dieser Spielzug ist oder ein späterer |
| `owns_star` | `who`, `place` | der Stern unter seiner Kontrolle ist |
| `explored` | `who`, `place` | es den Stern gesehen hat |
| `owns_systems` | `who`, `count` | so viele Sterne unter seiner Kontrolle sind |
| `colonies` | `who`, `count`, (`place`) | es so viele Kolonien hat |
| `population` | `who`, `at_least`, (`place`) | es so viele Einwohner hat |
| `building` | `who`, `number`, (`place`, `count`) | das Gebäude in so vielen Kolonien steht |
| `treasury`, `income` | `who`, `at_least` | so viel Geld in der Kasse ist, je Spielzug hereinkommt (BC, im deutschen Spiel MC) |
| `technology`, `leader` | `who`, `number` | es die Technologie kennt, der Anführer in seinem Dienst steht |
| `ships_at` | `who`, `place`, (`count`, `hull`) | so viele Schiffe dort im Orbit sind; `hull` ist 0 bis 5, diese Klasse oder größer |
| `contact`, `war` | `who`, `whom` | die beiden sich kennen, Krieg führen |
| `treaty` | `who`, `whom`, `treaty` | sie `non_aggression` (Nichtangriff), `alliance` (Bündnis), `trade` (Handel) oder `research` (Forschung) haben |
| `eliminated`, `won_council`, `beat_guardian`, `beat_invaders` | `who` | das Reich vernichtet ist, die Wahl im Rat gewonnen, den Wächter besiegt, die Heimat der Invasoren erobert hat |
| `flag` | `variable` | der Schalter gesetzt ist |
| `counter` | `variable`, `at_least` | der Zähler so hoch ist |
| `goal` | `goal`, (`state`) | das Ziel `open` (offen), `reached` (erreicht) oder `failed` (verfehlt) ist; ohne `state` erreicht |
| `difficulty` | `level` | die Stufe `easy`, `normal` oder `hard` ist |
| `group_alive` | `group`, (`count`) | von der Gruppe noch so viele Schiffe übrig sind |
| `group_lost` | `group` | es die Gruppe gab und kein Schiff von ihr übrig ist |
| `group_at` | `group`, `place`, (`count`) | so viele von ihnen dort im Orbit sind |

Die Bedingungen aus Abschnitt 9, `after` und `asked_for` (Abschnitt 10) und `chosen`, `race_pick` (Abschnitt 4) haben ihre Felder dort. `all`, `any` und `not` enthalten Bedingungen.

| Wirkung (`"do"`) | Felder | Was geschieht |
|---|---|---|
| `message` | `text`, (`from`) | der Text wird gezeigt, davor der Name des Reichs; ohne `from` der Titel deiner Kampagne |
| `show_goal` | `goal` | ein verborgenes Ziel erscheint |
| `end_goal` | `goal`, `state` | das Ziel endet als `reached` (erreicht) oder `failed` (verfehlt) |
| `set_flag` | `variable`, `value` | der Schalter ist `true` oder `false` |
| `add` | `variable`, `value` | der Zähler wächst um so viel, oder sinkt |
| `end_map` | `outcome` | die Karte endet: `won` (gewonnen), `lost` (verloren) oder ein Ergebnis, das ein Weg mit `"on"` nennt |
| `give_money` | `who`, `amount` | gibt Geld, oder nimmt es |
| `reveal_star` | `who`, `place` | das Reich hat den Stern gesehen |
| `change_planet` | `place`, `orbit`, `climate` (0 bis 9), `minerals` (0 bis 4), `size` (0 bis 4, darf fehlen) | ein Planet, auf dem niemand wohnt, bekommt ein anderes Klima, andere Bodenschätze und eine andere Größe |
| `scene` | `scene` | das Gespräch wird gezeigt (Abschnitt 10) |
| `game_event` | `event` (`closed_road`), `turns` (1 bis 100) | so viele Spielzüge lang fliegt kein Schiff zu einem anderen Stern (siehe unten) |

### Ein Überfall

Invasoren oder Monster kommen so stark, wie du es willst, und gehen wieder. Lege ihr Schiff in `designs` der Karte an, dann lass es mit `create_ships` kommen:

```json
"designs": [{ "id": "stranger", "kind": "invader", "hull": 1 }, { "id": "beast", "kind": "monster", "monster": 2 }]
```

```json
{ "do": "create_ships", "who": "invaders", "place": "gate", "design": "stranger", "count": { "easy": 1, "normal": 2, "hard": 4 } }
```

- **`who`** ist `"invaders"` (Invasoren) oder `"monsters"` (Monster), keine id eines Reichs; so darf auch kein Reich heißen. `"kind": "invader"` gehört zum ersten, `"monster"` zum zweiten.
- **Die Schiffe sind die des Spiels:** Du wählst Art und Anzahl. `hull` eines Invasors ist 0 bis 4, von klein bis sehr groß; seine Geräte wachsen mit der Stufe des Spiels. `monster` ist 0 (verödet die Welt, die es bombardiert), 1 (übernimmt Schiffe), 2 (das stärkste), 3 (greift nie an, steht aber im Weg) oder 4 (viele Geschütze einer Art). Mit `name` bekommen sie einen eigenen Namen.
- **Kommen und gehen:** Die Schiffe sind sofort am Stern, der Spieler hat also einen Spielzug zum Vorbereiten. Im nächsten Spielzug greifen sie an, was dort ist, eine Kolonie vor einer Flotte. Ohne `hold` gehen sie danach, auch wenn niemand dort war.
- **Der Spieler sieht sie** an einem Stern, den er erkundet hat, oder in Reichweite seiner Scanner. Sonst erzählt nur dein Text von ihnen; `reveal_star` hilft.
- **Kommen und bleiben:** Mit `"hold": true` und einer `group` bleiben sie und greifen jeden Spielzug an, bis `remove_group` sie sofort wegnimmt oder der Befehl `free` sie nach einem letzten Angriff gehen lässt.
- **Hat der Spieler sie besiegt?** `group_lost` stimmt auch, wenn sie gegangen sind. Frag nach `battle_won` mit dem `place`, oder ob die Gruppe verloren ist, bevor du sie gehen lässt.
- **Die eigenen Invasoren und Monster des Spiels merken nichts davon:** Nichts wird gezählt, keine Nachricht erzählt davon, und das Monster, das sonst Geld verlangt, verlangt keins. Sag es also selbst mit einer `message` oder einer `scene`.
- Computergegner sehen die Schiffe und wehren sich gegen sie. Bis der Überfall vorbei ist, siedelt niemand am Stern, und er ist blockiert.

### Geschlossene Wege

`{ "do": "game_event", "event": "closed_road", "turns": 5 }` ist das eigene Ereignis des Spiels, mit einer Dauer, die du wählst: In den nächsten 5 Spielzügen des Spielers fliegt kein Schiff von seinem Stern zu einem anderen, auch keines, das seinen Befehl schon hat. Schiffe unterwegs fliegen weiter, zur Heimat der Invasoren darf eine Flotte noch aufbrechen, und wer fern der Heimat eine Schlacht verliert, verliert die Schiffe, die fliehen würden. Völker, denen das Ereignis nichts ausmacht, macht es auch hier nichts aus. Die Karte sagt es in ihrer Ecke, die Nachrichten melden das Ende; dass es beginnt, sagst du selbst. Es wirkt auch mit `"random_events": false`. Ein zweites, während das erste läuft, zählt von vorn.

Schiffe, Kolonien, Gebäude, Technologien und Verträge: [`design/campaign.md`](design/campaign.md), Abschnitt 19 (englisch).

## 12. Zahlen, die in der Datei stehen

| Zahl | Werte |
|---|---|
| `banner` | 0 rot, 1 gelb, 2 grün, 3 weiß, 4 blau, 5 braun, 6 violett, 7 orange |
| `difficulty.game_levels` | 0 bis 4, die fünf Stufen des Spiels von der leichtesten zur schwersten |
| `personality` eines Computergegners | 0 und 1, 2, 3, 4, 5: von feindselig bis freundlich. 0 ist schnell beleidigt, 4 verzeiht keinen gebrochenen Vertrag |
| `race_pick`, `closed` | die Tabelle in Abschnitt 3 |

Völker, Technologien, Gebäude, Anführer und Teile von Schiffen: `openmoo2-tool campaign numbers` nennt die Arten, `openmoo2-tool campaign numbers race` die Zahlen einer Art mit ihren Namen.

## 13. Was in die nächste Karte mitkommt

Nichts, solange du nichts sagst: Jede Karte beginnt wie ein neues Spiel. `bring` in einer Karte sagt, was **in sie** mitkommt. Das Beispiel [`the-caravan`](design/campaign-format/the-caravan/campaign.json) hat drei Karten hintereinander.

```json
"bring": {
  "money": { "percent": 50, "max": { "easy": 400, "normal": 300, "hard": 200 }, "at_least": 50 },
  "technologies": { "max_cost": 400 },
  "leaders": { "choose": 2 }
}
```

| Was | Felder, alle dürfen fehlen | Was kommt |
|---|---|---|
| `money` | `percent` (0 bis 100, sonst 100), `max`, `at_least` | so viel vom Geld, aber nicht mehr als `max` und nicht weniger als `at_least`, auch wenn nichts übrig ist. Es kommt zu dem dazu, was jedes neue Spiel gibt |
| `technologies` | `max_cost`, `progress` | alle, deren Forschung höchstens so viele Punkte kostet; ohne `max_cost` alle. Mit ihnen der Fortschritt der Forschung, außer du schreibst `"progress": "reset"` |
| `leaders` | `choose` (0 bis 67) | höchstens so viele darf der Spieler mit ihrer Erfahrung und Stufe mitnehmen. Ohne `choose` kommen alle mit, die Platz finden |

Ein leeres `{}` hinter einem Namen heißt: alles davon. Fehlt der Name: nichts davon.

- **Die Tasche** enthält am Ende einer Karte das Geld, die bekannten Technologien und die Anführer im Dienst. Was zurückbleibt, wartet auf eine spätere Karte. Das gilt auch für Geld, das nicht mehr in die Staatskasse passt. In der Karawane kommen auf Schwer von 500 BC nur 200 über den Pass. Die übrigen 300 BC sind an der Küste wieder da.
- **Ein zweiter Versuch** auf einer Karte beginnt mit derselben Tasche.
- **Anführer wählen.** Schalte im Editor *Was er hat, kommt mit* ein. Für eine Grenze bearbeitest du in der Datei wie oben `bring` auf der Zielkarte. Wie bei `max` kannst du für `choose` je Schwierigkeitsgrad eine Zahl angeben. Bei null bleiben alle zurück.
  Können nicht alle mit, wegen deiner Grenze oder weil es nur vier Plätze jeder Art gibt, zeigt eine Seite vor der Einleitung Art, Stufe, Fähigkeiten und Unterhalt. Die Erfahrensten sind markiert, bis zu vier Schiffsoffiziere und vier Kolonieführer. Der Spieler kann beliebig viele abwählen, auch alle. Die übrigen warten in der Tasche. Bei einem neuen Versuch wählt er aus derselben Tasche neu. Ein Spielstand aus dem ersten Spielzug behält die Auswahl.
- **Anführer** behalten ihre Erfahrung. Wer mitkommt, verschwindet aus den Angeboten und Funden der neuen Karte. Kam der Offizier des Wächters mit, erhält der Sieger das Schiff ohne ihn. Wer wartet und erneut bei dir anheuert, behält die höhere Erfahrung. Stirbt er in deinem Dienst oder entlässt du ihn, scheidet er aus. Lehnst du sein Angebot ab oder stirbt er im Dienst eines Gegners, wartet er weiter.
- **Technologien,** die niemand erforschen kann, weil sie nur aus Funden oder von anderen stammen, haben keine Kosten und kommen nur ohne `max_cost`. Was die Einstellungen der neuen Karte aus dem Spiel lassen, wartet in der Tasche auf eine spätere: der Weg zu den Invasoren auf einer Karte ohne sie, und was nur eigenhändige Schlachten brauchen, auf einer Karte ohne diese.
- **Die Forschung geht weiter, wo sie stand:** Ein Feld, das auf der Karte davor fertig war, ist es auch auf dieser, soweit `max_cost` es erlaubt, und ebenso die endlosen Stufen hinter dem letzten Feld eines Zweigs, jede mit ihrem eigenen Preis. Punkte für ein Feld, das nicht fertig ist, kommen nicht mit.
  Bei beiden Preisen für *Alle Technologien eines Gebiets* bleibt das Feld für Technologien offen, die auf der neuen Karte dazukommen. Das gilt auch für noch verborgene Technologien, über die das Los entscheidet.
  Mit `"progress": "reset"` kommen nur die Technologien, und die Felder beginnen wie in jedem neuen Spiel: Ein Volk, das sich in einem Feld für eine Technologie entscheidet, kann dann die anderen noch erforschen. Ein Feld, dessen Technologien alle mitgekommen sind, ist trotzdem fertig.
- **Es ist vor `at_start` da,** deine Wirkungen, Ereignisse und Anteile vom Anfang (`of_start`) finden es also vor.
- **Die Seite vor der Einleitung** zeigt, was der Spieler erhält, auch den Mindestbetrag auf der ersten Karte und neue Technologien von Anführern. Beim Laden im ersten Spielzug erscheinen die ursprünglichen Nachrichten erneut. Die Wirkungen vom Anfang laufen nur einmal.
- **Eine Karte, für die man Geld braucht,** sollte ein `at_least` haben, sonst verdirbt eine schlechte Karte davor die ganze Geschichte.

Die Prüfung warnt, wenn keine frühere Karte die Tasche füllen kann. Eine Reserve kann schon auf der ersten Karte helfen. `race_picks` und `relations` bleiben noch ausgenommen.

### Schiffe und Entwürfe mitnehmen

Auf der Zielkarte schaltest du im Ablauf **Schiffe** und **Entwürfe** getrennt ein. Grenzen setzt du in der Datei. Hier legt die Karte ein Begleitschiff fest, nimmt bis zu drei Schiffe mit und ergänzt die Gruppe auf mindestens zwei.

```json
"designs": [{ "id": "escort", "hull": 1 }],
"bring": {
  "ships": { "choose": 3, "max_hull": 2, "at_least": 2, "reserve": "escort", "group": "veterans" },
  "leaders": {},
  "designs": true
}
```

- `"ships": {}` nimmt alle mit, die Platz haben, höchstens 500. Die Größen reichen von 0 bis 5. Beide Anzahlen reichen von 0 bis 500 und können je Schwierigkeitsgrad verschieden sein. Die Schiffe, die dein `at_start` erschafft, behalten immer ihren Platz. Höchstens 1000 Schiffe warten auf eine spätere Karte. Sind es mehr, bleiben zuerst Schiffe mit Offizier, dann Kriegsschiffe, dann größere Schiffe, dann Besatzungen mit mehr Erfahrung; die übrigen werden aufgegeben, und die Seite vor der Einleitung sagt, wie viele. Ein positives `at_least` braucht unter `reserve` einen Entwurf dieser Karte innerhalb der Größengrenze. Das Minimum darf `choose` nicht überschreiten. Die Prüfung warnt, wenn auf Schwer Schiffe ohne Mindestzahl erlaubt sind.
- Ankömmlinge und Ersatz beginnen am Heimatstern des Spielers. Ziele und Ereignisse können sofort `veterans` verwenden. Aufträge und unfertige Neubauten bleiben zurück. Schiffe im Flug oder im Umbau, Transporter, Kolonie- und Außenpostenschiffe können mitkommen. Schäden werden repariert. Name, Ausrüstung und Erfahrung der Besatzung bleiben.
- Ist ein Umbau noch nicht fertig, kommt das Schiff mit der bisherigen Ausrüstung. Gekaperte Schiffe bleiben gekapert. Nimmt auf diesem Weg keine Karte mehr Schiffe mit, können Offiziere allein mitkommen. Der Bericht zählt die Schiffe nach Ergebnis. **D** oder ein Rechtsklick zeigt die einzelnen Schiffe. **Esc** führt zur Einleitung.
- Auf Karten ohne taktischen Kampf warten eigene Entwürfe. Die automatischen Plätze bleiben den Schiffsklassen vorbehalten. Auf Karten mit taktischem Kampf gelten `knows` und `lacks` schon bei der Prüfung der Entwürfe.
- Erlaube für Schiffe mit Offizier auch Anführer. Eine Markierung wählt beide und belegt je einen Platz. Kann einer nicht mit, warten beide. Das gilt auch bei einer Sperre für die Geschichte. Nummern unterscheiden gleiche Schiffe. Ein neuer Versuch beginnt mit derselben Tasche.
- Ausrüstung, die du nicht kennst, bringt kein Forschungswissen. Bei einem gesperrten Bauteil wartet das Schiff. `"designs": true` übernimmt baubare Pläne auf die fünf Entwurfsplätze. Antrieb, Panzerung und Treibstoff richten sich beim Bau nach dem neuen Reich. Pro Platz kommt der neueste baubare Plan mit; die Entwürfe, mit denen jedes neue Spiel beginnt, kommen zuletzt. Die anderen warten. `remove_ships` in `at_start` nimmt jedes Schiff des Reichs ohne Gruppe, das in dem Moment da ist: die Startflotte des neuen Spiels, aber auch Schiffe, die eine frühere Zeile deines `at_start` erschaffen hat. Schreibe es also vor `create_ships`, oder gib den neuen Schiffen eine Gruppe. Die mitgekommenen Schiffe und die Reserve bleiben. In einem späteren Ereignis nimmt es jedes Schiff ohne Gruppe. Der Bericht nennt Ankömmlinge, Gründe fürs Warten, fehlenden Ersatz und die Kosten je Spielzug für überschrittene Kommandopunkte.

### Einen Anführer für die Geschichte aufheben

Soll Anführer 12 erst auf der zweiten Karte auftreten, schreibe auf **beide** Karten `"reserved_leaders": [12]`. Nimm Zahlen von 0 bis 66, jede nur einmal. Im Editor wählst du die Karte, suchst mit den Pfeilen den Anführer und schaltest **Sperren** ein.
Kein Reich bekommt ihn durch ein Angebot, einen Fund oder die Belohnung des Wächters. In der Tasche wartet er, auch wenn sonst alle mitkommen.
Der Spieler wählt nur, wenn mehrere verfügbare Anführer um die Plätze konkurrieren. Ist für eine Art kein Platz frei, warten auch diese Anführer.

Setze auf der zweiten Karte diese Wirkung in ein Ereignis oder in die Liste `then` einer Antwort im Gespräch.

```json
{ "do": "give_leader", "who": "player", "number": 12 }
```

Für `who` nimmst du die Kennung des Reichs. Der Anführer tritt kostenlos in Dienst und bringt seine üblichen Geschenke mit. Das Reich braucht einen Platz der passenden Art. Scheitert das Geschenk, bleibt die Sperre bestehen.
Bleibt durch das Geschenk kein Platz für ein offenes Angebot, verfällt es. Kam Offizier 65 durch die Geschichte, kehrt er auch nach Entlassung oder Tod nicht mit dem Schiff des Wächters zurück. Die Festung der Invasoren kämpft ohne Offizier 66, solange du ihn sperrst oder er einem Reich dient.
Soll der Zufall entscheiden, schreibe `{ "do": "allow", "kind": "leader", "number": 12 }`. Mit `forbid` sperrst du einen freien Anführer wieder. Beides gilt für alle Reiche, nimmt eine Zahl oder eine Liste mit bis zu 16 Zahlen und lässt Anführer im Dienst auf ihrem Platz.
Im Editor findest du alle drei Wirkungen bei den Zielen und Ereignissen. Hinweise auf eine frühere Anstellung oder einen Konflikt mit `bring` helfen dir, den Weg zu prüfen. Du kannst trotzdem spielen.

## 14. Was die Forschung darf

Du bestimmst, wie weit die Forschung in deiner Geschichte geht. `research` oben in der Datei (neben `start`) gilt für jede Karte; derselbe Block in einer Karte geht vor, jedes Wort für sich. Was du weglässt, ist wie in jedem Spiel. Es gilt für alle Reiche der Karte, so läuft dem Spieler niemand davon.

```json
"research": { "endless": false, "max_cost": { "easy": 4500, "normal": 2750, "hard": 1500 }, "locked": [170] }
```

| Wort | Werte | Was es tut |
|---|---|---|
| `endless` | `true`, `false` | `false`: Die Stufen hinter dem letzten Feld eines Zweigs gibt es nicht, die Forschung endet mit diesem Feld |
| `max_cost` | Forschungspunkte | alles, was mehr kostet, ist gesperrt, auch die endlosen Stufen, wenn schon die erste mehr kostet. Spätere Stufen kosten immer mehr und bleiben offen: `"endless": false` beendet sie |
| `locked` | Zahlen von Technologien | niemand bekommt sie: nicht durch Forschung, Handel, Diebstahl, Funde oder Geschenke, und sie kommen nicht aus der Karte davor mit. Wer eine kennt, behält sie |

**Ein Reich, das am Anfang anders ist,** sagt es in `empires`:

```json
{ "id": "stranger", "control": "computer", "knows": [170], "lacks": [168] }
```

- **`knows`:** Es hat diese vom Anfang der Karte an, auch wenn sie gesperrt sind: So kann ein Reich haben, was sonst niemand je bekommt.
- **`lacks`** gilt nach `knows`, auch für indirekt gelernte Technologien. Das Reich beginnt unabhängig von der Technologiestufe und früheren Karten ohne sie. Es kann sie erforschen, wenn sie nicht gesperrt sind. Was die Regierung ändert und die drei Technologien, die jedes Volk von Anfang an hat, lassen sich nicht entfernen.
- Für den Anfang der Kampagne schreib es in ihre erste Karte.

**Die Geschichte kann sperren und freigeben,** in `then` eines Ereignisses, eines Ziels oder einer Antwort und in `at_start`:

```json
{ "do": "allow", "kind": "technology", "number": 170 }
{ "do": "forbid", "kind": "technology", "number": [40, 41], "who": "stranger" }
```

- `number` ist eine Technologie oder eine Liste von höchstens 16; ohne `who` gilt es für alle.
- **`allow` gibt frei, was gesperrt war,** auch wenn das Feld der Technologie längst fertig ist: Es öffnet sich für diese noch einmal. Was der Spieler dort übergangen hat, bleibt übergangen. Bei einer Technologie, die nie gesperrt war, tut `allow` nichts; für eine übergangene schreib erst `forbid`, dann `allow`.
  Bei einem Volk, für das das Los entscheidet, bleibt das bisherige Angebot bestehen. Die freigegebenen Technologien können später gezogen werden.
- **`forbid` nimmt niemandem etwas weg.** Ein laufendes Projekt für eine Technologie, die jetzt gesperrt ist, endet, seine Punkte warten auf das nächste.
- Sag es dem Spieler mit einer `message` daneben, das Spiel sagt von selbst nichts. Im Baum der Technologien steht ein Stern (`*`) vor dem, was gesperrt ist, und vor dem "..." eines Zweiges, der wegen einer Sperre dort endet.
- **Ein Feld, in dem alles gesperrt ist,** wird übergangen, und der Zweig geht dahinter weiter. Was dahinter fertig wurde, ist auch auf der nächsten Karte fertig, selbst wenn die nichts sperrt: Das übergangene Feld ist dort offen. Ist gar nichts mehr übrig, fragt niemand, was erforscht werden soll, und die Computergegner geben ihren Leuten andere Arbeit.

Die Zahlen: `openmoo2-tool campaign numbers technology`. Die Prüfung warnt, wenn ein nötiges Ziel auf eine Technologie wartet, die gesperrt ist und die nichts freigibt oder hergibt. Das Beispiel [`the-caravan`](design/campaign-format/the-caravan/campaign.json) sperrt eine und gibt sie auf der letzten Karte frei. Gebäude und Schiffsklassen (`"kind": "building"`, `"hull"`) gehören zum Format, aber diese Version des Spiels kann sie noch nicht sperren und sagt das.

## 15. Gib sie weiter

```
openmoo2-tool campaign pack my-campaign my-campaign.omcampaign
```

macht aus dem Ordner **eine Datei**. Zieh sie ins Fenster des Remakes. Das Programm prüft sie und zeigt Name, Autor,
Version, Beschreibung, Sprachen und Prüfzahl. Wenn du zustimmst, legt es eine Kopie in den Ordner `campaigns` neben
den Spielständen und sagt das. Du kannst sie auch selbst dort ablegen. Endet die Datei noch auf `.zip`, ändere die Endung in
`.omcampaign`, ohne sie zu entpacken.

Bei gleicher Prüfzahl hast du die Datei schon. Bei einer anderen Datei mit derselben ID kannst du **Ersetzen** oder
**Beide behalten** wählen. Hat jemand die Datei bei gleicher Version geändert, vergleiche die beiden Prüfzahlen,
bevor du dich entscheidest. Begonnene Spiele behalten ihre eigene Kopie.

- **Erhöhe die Version** (`"version"` in `package`) bei jeder Datei, die du weitergibst, und ändere nie die `id`: Zwei Dateien mit einer `id` sind Versionen einer Kampagne.
- **Eine `readme.txt` und eine `licence.txt`** neben `campaign.json` kommen mit in die Datei, für alle, die hineinsehen. Das Spiel liest sie nicht. Alles andere im Ordner bleibt draußen, und das Werkzeug nennt es.
- **Die Prüfzahl** in der Liste ist die der Datei. Zwei Spieler mit derselben Zahl haben dieselbe Kampagne. Auch `openmoo2-tool campaign info my-campaign.omcampaign` zeigt sie.
- **Dein Ordner bleibt deine Arbeit.** Ein Ordner hat eine andere Zahl als die Datei und kann sich jederzeit ändern. Wer deine Kampagne begonnen hat, spielt sie zu Ende, wie sie war, auch wenn du eine neuere weitergibst.
- **Mit einem Skript** ([`modding/scripts.de.md`](modding/scripts.de.md)) wird der Spieler gefragt, bevor es zum ersten Mal läuft.
- **Höchstens** 64 MiB, und alle Texte zusammen 4 MiB. `openmoo2-tool campaign check my-campaign.omcampaign` sagt, ob man eine Datei spielen kann, die du bekommen hast, und warum nicht.

## 16. Die Seite nach einer Karte und die Urkunde am Ende

Nach jeder Karte liest der Spieler **eine Seite**: Sieg oder Niederlage, die Ziele und was aus ihnen wurde, Spielzüge, Medaille, Punkte, Kämpfe, was mitkommen kann. Am Ende der Kampagne kommt hinter dem
Nachwort **die Urkunde**: sein Rang und seine Punkte, sein Weg mit einem `?` für jeden Weg, den er nicht gesehen hat, eine Zeile für jede Karte, die Summen. Beide gibt es von selbst. Du bestimmst, was bewertet wird, und kannst
eigene Worte dazuschreiben. Das Beispiel [`the-caravan`](design/campaign-format/the-caravan/campaign.json) hat alles davon.

```json
"ranks": [{ "points": 0, "name": "rank.porter" }, { "points": 300, "name": "rank.leader" }],

"medals": { "gold_turns": 40, "silver_turns": { "easy": 80, "normal": 60, "hard": 50 } },
"result_lines": [
  { "text": "well.behind" },
  { "on": "lost", "text": "well.lost" },
  { "when": { "is": "flag", "variable": "friends" }, "text": "well.friends" }
],

"card_lines": [{ "when": { "is": "difficulty", "level": "hard" }, "text": "sea.hard" }, { "text": "sea.card" }]
```

| Feld | Wo | Was es tut |
|---|---|---|
| `points` | ein Ziel, ein Ende | so viele Punkte, wenn das Ziel erreicht ist oder das Ende kommt |
| `medals` | eine Karte | Bronze für einen Sieg, Silber innerhalb von `silver_turns`, Gold innerhalb von `gold_turns` mit allen Zielen, die der Spieler sah. Jeder Spielzug, der bis `silver_turns` übrig bleibt, gibt 2 Punkte, höchstens 100 |
| `ranks` | ganz oben in der Datei | 1 bis 5 Namen, jeder mit den Punkten, ab denen er gilt, aufsteigend. Verglichen werden die Punkte der ganzen Kampagne nach den Prozenten des Schwierigkeitsgrads: 80 bei leicht, 100 bei normal, 130 bei schwer. Mit weniger Punkten, als der erste verlangt, gibt es keinen Rang |
| `result_lines` | eine Karte | bis zu 10 Zeilen auf ihrer Seite. `on` = nur bei diesem Ergebnis, wie in einem Link: `won`, `lost` oder ein Name aus `end_map`. Ohne `on` steht die Zeile nach jedem Ergebnis außer einer Niederlage. `when` fragt nach der Geschichte, wie sie am Ende der Karte ist |
| `card_lines` | ein Ende | bis zu 10 Zeilen auf der Urkunde, mit `when` |

- **Keine Medaillen, keine Spalte.** Eine Kampagne, in der keine Karte `medals` hat, zeigt keine, und eine, in der nichts Punkte gibt, hat keine Punkte, keine Summe und keinen Rang.
- **Ohne `ranks`** hat das Spiel fünf eigene Namen: Kadett, Leutnant, Kapitän, Kommodore, Admiral. Sie gelten ab 0, 25, 50, 75 und 100 Prozent der Punkte, die die Ziele der Karten auf diesem Weg und sein Ende zusammen haben.
- **Eine Niederlage** gibt keine Medaille. Ihre Seite sagt, warum die Karte verloren ist. Beendet sie ein Ereignis von dir, weißt nur du, was geschehen ist: Schreib eine Zeile mit `"on": "lost"`, sonst sagt die Seite nur, dass ein Ereignis der Geschichte die Karte beendet hat, und die Prüfung erinnert dich daran. Geht die Geschichte nicht weiter, hat die Seite zwei Knöpfe: noch einmal und aufhören.
- **Ein neuer Versuch kostet nichts,** aber die Urkunde nennt die Versuche und die Spielzüge, die sie gebraucht haben.
- **Die Spielzeit** wird gezeigt und nie bewertet.
- **Die nicht gesehenen Wege** werden nur gezählt, ihre Titel stehen nicht da. Was die Antworten am Anfang verschlossen haben, zählt nicht.
- Mit `"saving": "never"` gibt es keine Punkte, keine Medaillen und keine Urkunde.
- **Dein eigener Test im Editor** zeigt die Medaillen, die Punkte und die Urkunde, wie ein Spieler sie sieht, und behält nichts davon.
- **Im Editor:** Auf dem Bild der Geschichte hat eine Karte Silber und Gold mit ihren Spielzügen, ein Ende seine Punkte und die eigenen Ränge, die für die ganze Kampagne gelten. Jedes davon legt seine Texte in die Tabelle der Texte. Zeilen mit einer Bedingung schreibst du in die Datei.
