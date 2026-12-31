# Deine erste Kampagne in einer halben Stunde

[English](campaign-first.md)

Eine Geschichte mit zwei Karten, von Hand in einem Texteditor: ein Ziel, ein Nachbar, der redet, ein Weg, der sich teilt, zwei Enden. Du brauchst OpenMOO2, einmal mit deiner
Kopie des Spiels gestartet, und keine Programmierkenntnisse. (Das Spiel baut mit dir auch Kampagnen, mit einem Assistenten und einem Bild der Geschichte: **Kampagne**, **Selbst bauen**.)

**Unter Windows lass dir zuerst die Endungen der Dateien zeigen:** im Fenster eines Ordners "Ansicht", "Einblenden", "Dateinamenerweiterungen". Sonst heißt eine Datei
`campaign.json` in Wahrheit vielleicht `campaign.json.txt`. Im Editor (Notepad) wähle beim Speichern als Typ "Alle Dateien" und als Codierung "UTF-8".

## 1. Eine Karte

Mach einen Ordner `two-roads` und darin einen Ordner `text`:

```
two-roads
├── campaign.json
└── text
    └── de.json
```

`campaign.json` sagt, was geschieht. Kopiere es so, wie es ist:

```json
{
  "format": "openmoo2-campaign",
  "format_version": "1.0",
  "package": {
    "id": "your-name.two-roads",
    "version": "1.0.0",
    "title": "title",
    "summary": "summary",
    "authors": [{ "name": "Your Name" }],
    "licence": "CC0-1.0",
    "languages": ["de"],
    "default_language": "de"
  },
  "start": "valley",
  "player": { "race": 5 },
  "nodes": [
    {
      "id": "valley",
      "kind": "map",
      "title": "valley.title",
      "galaxy": { "source": "generated", "seed": "random", "size": 0 },
      "game": { "random_events": false, "invaders": false },
      "empires": [
        { "id": "you", "control": "human" },
        { "id": "neighbour", "control": "computer" }
      ],
      "briefing": { "pages": [{ "text": "valley.briefing" }] },
      "goals": [
        {
          "id": "settle",
          "need": "required",
          "when": { "is": "owns_systems", "who": "you", "count": 3 },
          "until_turn": { "easy": 90, "normal": 70, "hard": 50 }
        }
      ],
      "links": [{ "on": "won", "to": "alone" }]
    },
    {
      "id": "alone",
      "kind": "ending",
      "title": "alone.title",
      "result": "victory",
      "epilogue": [{ "text": "alone.text" }]
    }
  ]
}
```

In `text/de.json` stehen die Worte. Wo `campaign.json` einen Text will, nennt es einen von diesen:

```json
{
  "title": "Zwei Wege",
  "summary": "Ein kleines Tal voller Sterne, und ein Nachbar, der reden will.",
  "valley.title": "Das Tal",
  "valley.briefing": "Deine Schiffe haben ein stilles Tal voller Sterne gefunden.\nBesiedle es, bevor es ein anderer tut.",
  "alone.title": "Allein",
  "alone.text": "Das Tal gehört dir, und es ist sehr still."
}
```

So liest du das:

- `nodes` sind die **Stationen** der Geschichte, hier eine Karte und ein Ende. `start` nennt die erste, `links` sagen, wohin es von dort geht. Jede `id` ist ein Name, den du
  erfindest (kleine Buchstaben, Ziffern, `_`, kein Umlaut), und du nimmst ihn überall, wo du die Sache meinst.
- `empires` sind die Reiche dieser Karte: du und ein Computergegner. Ein Volk, das nicht genannt ist, wird ausgelost.
- `goals`: Du gewinnst, wenn du je nach Schwierigkeitsgrad bis Spielzug 90, 70 oder 50 drei Sternsysteme hältst. Den Satz dazu schreibt das Spiel selbst. Gelingt es nicht,
  darfst du die Karte noch einmal versuchen.
- `"seed": "random"` macht jedes Mal eine andere Galaxie.

**Vier Regeln für das Schreiben** (es heißt JSON): Namen und Texte stehen zwischen geraden Anführungszeichen `"`; Zahlen, `true` und `false` haben keine; zwischen zwei
Einträgen steht ein Komma, hinter dem letzten keines; jede `{` und jede `[` wird wieder geschlossen. Eine neue Zeile mitten im Text heißt `\n`.

## 2. Prüfe sie

Öffne ein Terminal in dem Ordner, in dem `two-roads` **liegt**, nicht darin.

*Windows:* Rechtsklick auf eine leere Stelle im Fenster dieses Ordners, "In Terminal öffnen" (Windows 10: mit gedrückter Umschalttaste, "PowerShell-Fenster hier öffnen"). Dann
diese zwei Zeilen; hast du beim Einrichten einen anderen Ordner gewählt oder eine tragbare Kopie, nimm deren Ordner (für alle Benutzer installiert ist es
`C:\Program Files\OpenMOO2`):

```powershell
Set-Alias openmoo2 "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2.exe"
Set-Alias openmoo2-tool "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2-tool.exe"
```

*Linux:* Im AppImage stecken beide Programme. Schreib den Ort und den Namen deiner Datei:

```sh
alias openmoo2="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage'"
alias openmoo2-tool="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage' --tool"
```

Dann, jetzt und nach jeder Änderung:

```
openmoo2-tool campaign check two-roads --language de
```

Es sagt `Die Kampagne ist spielbar`, oder es nennt jeden Fehler mit Datei und Zeile ([die häufigsten](#wenn-etwas-nicht-stimmt)). Es ändert nichts.

## 3. Spiel sie

```
openmoo2 --campaign two-roads
```

Oder leg den Ordner `two-roads` in den Ordner `campaigns` neben deinen Spielständen (`%APPDATA%\OpenMOO2\campaigns` unter Windows, `~/.local/share/OpenMOO2/campaigns` unter
Linux); dann steht sie im Hauptmenü in der Liste **Kampagne**. Die Taste O auf der Karte zeigt die Ziele.

## 4. Der Nachbar redet

Ein **Ereignis** wartet auf etwas und tut dann etwas. Setz das in die Karte, zwischen `goals` und `links`:

```json
      "triggers": [
        {
          "id": "greeting",
          "when": { "is": "turn_reached", "turn": 2 },
          "then": [{ "do": "message", "from": "neighbour", "text": "greeting" }]
        }
      ],
```

und diese Zeile in `text/de.json` (denk an das Komma hinter der Zeile davor):

```json
  "greeting": "In diesem Tal ist Platz für uns beide, {ruler}.\nSchließe einen Pakt mit uns, oder bleib allein."
```

Im Spielzug 2 redet der Nachbar. Aus `{ruler}` wird der Name des Spielers; mehr solche Namen stehen im [Format](design/campaign.md#11-texts-and-languages) (englisch).
Worauf ein Ereignis warten kann und was es tun kann: [Bedingungen](design/campaign.md#4-goals-failures-conditions), [Wirkungen](design/campaign.md#5-events-and-effects); verlorene Schiffe, Kämpfe, Hunger und mehr: [was eine Karte zählt](campaign-start-guide.de.md#9-was-eine-karte-zählt).

## 5. Der Weg teilt sich

Der Spieler antwortet mit dem, was auf der Karte geschieht. Mit einem Nichtangriffspakt endet sie im Frieden; ohne ihn gewinnt er allein, und der Krieg kommt. Drei Änderungen:

1. Ein zweites Ereignis, `pact`, beendet die Karte mit einem Ergebnis, das du selbst benennst, hier `peace`.
2. Die `links` der Karte haben für jedes Ergebnis einen Weg. **Der erste, der passt, zählt.** Ein Weg ohne `on` passt zu allem außer einer Niederlage und gehört darum ans Ende.
3. Zwei Stationen mehr: die zweite Karte `siege` und das Ende `together`.

Das ganze `campaign.json` sieht jetzt so aus:

```json
{
  "format": "openmoo2-campaign",
  "format_version": "1.0",
  "package": {
    "id": "your-name.two-roads",
    "version": "1.0.0",
    "title": "title",
    "summary": "summary",
    "authors": [{ "name": "Your Name" }],
    "licence": "CC0-1.0",
    "languages": ["de", "en"],
    "default_language": "de"
  },
  "start": "valley",
  "player": { "race": 5 },
  "nodes": [
    {
      "id": "valley",
      "kind": "map",
      "title": "valley.title",
      "galaxy": { "source": "generated", "seed": "random", "size": 0 },
      "game": { "random_events": false, "invaders": false },
      "empires": [
        { "id": "you", "control": "human" },
        { "id": "neighbour", "control": "computer" }
      ],
      "briefing": { "pages": [{ "text": "valley.briefing" }] },
      "goals": [
        {
          "id": "settle",
          "need": "required",
          "when": { "is": "owns_systems", "who": "you", "count": 3 },
          "until_turn": { "easy": 90, "normal": 70, "hard": 50 }
        }
      ],
      "triggers": [
        {
          "id": "greeting",
          "when": { "is": "turn_reached", "turn": 2 },
          "then": [{ "do": "message", "from": "neighbour", "text": "greeting" }]
        },
        {
          "id": "pact",
          "when": { "is": "treaty", "who": "you", "whom": "neighbour", "treaty": "non_aggression" },
          "then": [{ "do": "end_map", "outcome": "peace" }]
        }
      ],
      "links": [{ "on": "peace", "to": "together" }, { "on": "won", "to": "siege" }]
    },
    {
      "id": "siege",
      "kind": "map",
      "title": "siege.title",
      "galaxy": { "source": "generated", "seed": "random", "size": 0 },
      "game": { "random_events": false, "invaders": false },
      "empires": [
        { "id": "you", "control": "human" },
        { "id": "neighbour", "control": "computer" }
      ],
      "at_start": [
        { "do": "give_money", "who": "you", "amount": { "easy": 300, "normal": 200, "hard": 100 } },
        { "do": "declare_war", "who": "neighbour", "whom": "you" }
      ],
      "briefing": { "pages": [{ "text": "siege.briefing" }] },
      "goals": [
        {
          "id": "hold",
          "need": "required",
          "when": { "is": "owns_systems", "who": "you", "count": 2 },
          "hold_turns": 20
        }
      ],
      "links": [{ "on": "won", "to": "alone" }]
    },
    {
      "id": "together",
      "kind": "ending",
      "title": "together.title",
      "result": "victory",
      "epilogue": [{ "text": "together.text" }]
    },
    {
      "id": "alone",
      "kind": "ending",
      "title": "alone.title",
      "result": "victory",
      "epilogue": [{ "text": "alone.text" }]
    }
  ]
}
```

Die neuen Texte in `text/de.json`:

```json
  "together.title": "Gemeinsam",
  "together.text": "Ihr habt euch das Tal geteilt, und nie ist ein Schuss gefallen.",
  "siege.title": "Die Belagerung",
  "siege.briefing": "Du hast nicht geantwortet. Jetzt führen die {empire:neighbour} Krieg gegen dich.\nHalte zwei Sternsysteme, bis Hilfe kommt."
```

Neu ist hier: `at_start` geschieht vor dem ersten Spielzug, und bei `hold_turns` muss das Ziel 20 Spielzüge hintereinander stimmen. Ohne einen Weg für `lost` versucht der
Spieler die Karte nach einer Niederlage noch einmal; mit `{ "on": "lost", "to": ... }` geht die Geschichte stattdessen weiter.

**Um die zweite Karte gleich zu sehen,** schreib eine Weile `"start": "siege"`. Die Prüfung warnt dann, dass zu `valley` und `together` niemand kommt; stell es am Ende zurück.

## 6. Eine andere Sprache

`languages` oben nennt schon Englisch, darum sagt die Prüfung: `In der Sprache en gibt es noch gar keine Texte`. Kopiere `text/de.json` nach `text/en.json` und
übersetze, was hinter den Doppelpunkten steht, nie die Namen davor. Fehlt dort ein Text, erscheint der in der `default_language`. Das Spiel zeigt Englisch und
Deutsch; seine Schrift hat die Zeichen dieser beiden Sprachen, und die Prüfung nennt jedes Zeichen, aus dem ein Fragezeichen würde.

Die fertige Kampagne, mit Englisch als Hauptsprache: [`two-roads`](design/campaign-format/two-roads/campaign.json).

## 7. Jemand spricht in einem Raum

Im Abschnitt 4 redet der Nachbar in einem Fenster. In einem Raum des Spiels ist er auch zu sehen. Schreib das Gespräch oben in die Datei, vor `nodes`, und lass das Ereignis `greeting` es zeigen, anstelle seiner `message`. Gib dem Nachbarn vorher auf beiden Karten ein eigenes Volk, `{ "id": "neighbour", "control": "computer", "race": 9 }`:
`race` im Raum ist dieselbe Zahl, sonst spricht der Botschafter eines anderen Volks:

```json
  "scenes": [
    {
      "id": "visit",
      "room": { "scene": "audience", "race": 9 },
      "talk": [
        { "by": "neighbour", "text": "visit.one" },
        { "by": { "name": "visit.clerk" }, "text": "visit.two" }
      ]
    }
  ],
```

```json
          "then": [{ "do": "scene", "scene": "visit" }]
```

Dazu gehören drei Texte: `visit.one`, `visit.two` und der Name `visit.clerk`.

| `scene` in `room` | Wo |
|---|---|
| `audience`, mit `race` | der Audienzraum dieses Volks mit seinem Botschafter |
| `news` | das Nachrichtenstudio |
| `invaders` | die Halle der Invasoren |
| `council`, mit `race` oder ohne | der Ratssaal, mit einem Abgeordneten dieses Volks oder leer |
| `leader`, mit `leader` | das Porträt dieses Anführers in einem Fenster |
| gar kein `room` | das gewöhnliche Fenster |

`by` sagt, wer spricht: ein Reich der Karte, `{ "leader": 12 }` oder `{ "name": "visit.clerk" }` für jemanden, den du dir ausdenkst; sein Name steht dann in der Datei mit den Texten. Ohne `by` stehen
nur die Worte da. Jede Taste blättert weiter, Escape verlässt das Gespräch.

**Zwischen zwei Karten** geht dasselbe in einer Folge (`"kind": "sequence"`), mit diesen Schritten:

| Schritt | Zeigt |
|---|---|
| `{ "show": "game_scene", "scene": "news", "by": { "name": "..." }, "text": "..." }` | jemand spricht in einem Raum; `race` und `leader` wie oben. Schritte hintereinander im selben Raum sind ein Gespräch |
| `{ "show": "game_video", "clip": "defeat", "text": "..." }` | einen Film des Spiels, danach den Text im Fenster (`text` darf fehlen) |
| `{ "show": "scene", "scene": "visit" }` | ein Gespräch aus `scenes`. Ein Reich kann darin nicht sprechen: Zwischen zwei Karten gibt es keines |

Die Filme: `intro`, `victory`, `council_victory`, `invaders_beaten`, `defeat`, `invaders_attack`, `invaders_home`, `colony_devoured`, `planet_destroyed`, `guardian_beaten`. Escape verlässt die ganze Folge; was
in ihrem `then` steht, geschieht trotzdem. Kommt noch eine Frage, führt Escape zu ihr.

**Und der Spieler antwortet.** Setz `answers` hinter das `talk` der Szene, mit einem Komma dazwischen:

```json
      "answers": [
        { "id": "why", "text": "visit.why", "reply": [{ "by": "neighbour", "text": "visit.because" }], "again": true },
        { "id": "pact", "text": "visit.pact",
          "then": [{ "do": "set_treaty", "who": "you", "whom": "neighbour", "treaty": "non_aggression" }] },
        { "id": "no", "text": "visit.no" }
      ]
```

Dazu gehören die vier Texte `visit.why`, `visit.because`, `visit.pact` und `visit.no`.

| Feld einer Antwort | Was es tut |
|---|---|
| `id`, `text` | ihr Name, und was der Spieler sagt; 1 bis 6 Antworten |
| `needs`, `needs_text` | eine Bedingung; solange sie nicht stimmt, ist die Antwort blass und nicht wählbar, und `needs_text` sagt, warum |
| `reply` | Zeilen wie in `talk`, die danach gesprochen werden |
| `then` | Wirkungen wie bei einem Ereignis. Sie geschehen sofort |
| `"again": true` | nach der Erwiderung kommt die Frage noch einmal, ohne diese Antwort |
| `to` | das Gespräch geht mit dieser Szene weiter. Sie muss in `scenes` weiter unten stehen, damit jedes Gespräch endet |

Eine Antwort darf weder `needs` noch `again` haben, sonst fände der Spieler vielleicht kein Ende; die Prüfung sagt das. Die letzte Zeile des Gesprächs ist die Frage und steht über den Antworten. **Der Spielzug
endet erst, wenn geantwortet ist.** Mit Escape kann der Spieler vorher die Karte ansehen, die Taste zum Beenden des Spielzugs fragt dann wieder. Zwischen zwei Karten kann `then` nur `set_flag` und `add`, und `needs` fragt nur nach dem, was die Geschichte weiß.

**Vor der Einleitung einer Karte** spricht jemand mit `"briefing": { "scene": "visit", "pages": [...] }`.

**Später:** Die Bedingung `{ "is": "after", "scene": "visit", "turns": 3 }` stimmt drei Spielzüge nach dem Gespräch; statt `scene` geht auch `event` oder `goal`. `{ "is": "asked_for", "who": "you", "whom": "neighbour" }` stimmt, wenn der
Spieler in diesem Spielzug selbst ein Gespräch mit dem Nachbarn begonnen hat. Setz sie nur zusammen mit einem `turn_reached` in ein `any`, sonst sieht mancher das Ereignis nie.

**Ein eigenes Datum:** Mit `"date": 41200` beginnt eine Karte bei Sternzeit 4120,0. Das ist nur zu sehen, alle Bedingungen zählen weiter die Spielzüge der Karte. `{date}` in einem Text nennt das Datum.

**Weiterspielen:** Ist das letzte nötige Ziel erreicht und ein freiwilliges noch offen, fragt das Spiel, ob es mit der Geschichte weitergeht oder ob der Spieler noch bleibt. Den Sieg nimmt ihm dann nichts mehr. Dafür musst du nichts schreiben.

Bilder und Filme kommen aus den Spieldaten des Spielers. Fehlt ein Raum, stehen die Worte im gewöhnlichen Fenster, und der Spieler liest einmal, warum. Ein Film, der fehlt, wird ausgelassen, sein Text bleibt. Die Geschichte geht in jedem Fall weiter. Zum Abschreiben: [`the-visitors`](design/campaign-format/the-visitors/campaign.json).
Mehr: [jemand spricht](campaign-start-guide.de.md#10-jemand-spricht).

## Welche Zahl ist was

Völker, Technologien, Gebäude und Teile von Schiffen stehen als Zahl in der Datei, denn ihre Namen gehören zu deiner Kopie des Spiels. Sie verrät sie dir:

```
openmoo2-tool campaign numbers race
openmoo2-tool campaign numbers --find laser
```

**Die Nummer eines Sterns** brauchst du für ein Ziel an einem bestimmten Ort. Gib der Karte als `seed` eine Zahl, dann ist es jedes Mal dieselbe Galaxie. Starte sie, speichere, und
lass dir die Sterne des Spielstands zeigen, jeden mit seiner Nummer und seinem Namen (`SPIELSTAND` ist die Datei, etwa `SAVE3.omsave`):

```
openmoo2-tool campaign stars SPIELSTAND
```

Dann schreib `"places": [{ "id": "gate", "star": 12 }]` in die Karte und das Ziel `{ "is": "owns_star", "who": "you", "place": "gate" }`. Ein Ort kann auch einen `name` haben.

**Das Ende immer wieder spielen:** Hast du eine Station einmal erreicht, führt die Liste der Kampagnen dorthin zurück: Wähle deine Kampagne, drück **Stationen**, dann **Hier neu beginnen**. So ein Lauf spielt die Dateien, wie sie an seinem Anfang waren;
nach einer Änderung beginne die Kampagne neu.

## Wenn etwas nicht stimmt

Ein Fehler sieht so aus: `campaign.json, Zeile 31, Station valley: ...`. Der Windows-Editor zeigt unten, in welcher Zeile du bist.

| Die Prüfung sagt | Das hilft |
|---|---|
| `am Ende dieser Zeile fehlt ein Komma` | setz es hinter das letzte Zeichen dieser Zeile |
| `ab Zeichen 24 folgt etwas, das nicht dorthin gehört` | davor fehlt ein Komma; oder mitten im Text steht ein Anführungszeichen: Schreib dort `\"` |
| `hier beginnt etwas Neues, aber die Klammer { aus Zeile 22 ist noch offen` | der Eintrag davor wurde nicht geschlossen: Setz die `}` oder `]` dahinter, vor das Komma |
| `das letzte Komma vor } ist zu viel` | der letzte Eintrag hat keines |
| `die Datei ist zu Ende, aber die Klammer { aus Zeile 20 ist noch offen` | eine Klammer fehlt, meist nicht ganz am Ende, sondern hinter dem Teil, den du zuletzt geändert hast |
| `Hier gilt nur das gerade Anführungszeichen "` | eine Textverarbeitung macht krumme; nimm einen einfachen Texteditor |
| `eine Karte kennt "gaols" nicht; meinst du "goals"?` | ein Name des Formats ist verschrieben |
| `Auf dieser Karte gibt es kein Reich "neighbor".` | die `id` ist dort anders geschrieben |
| `Ein Text fehlt: "greeting" (de).` | die Zeile steht nicht in `text/de.json`; ist nur ihr Name verschrieben, sagt es die Prüfung |
| `Die Datei text/de.json.txt wird nicht benutzt.` | die Endung ist versteckt: Lass sie dir zeigen und benenne die Datei um |
| `ist nicht als UTF-8 gespeichert` | speichere die Datei noch einmal und wähle die Codierung UTF-8 |
| `Den Weg zu "siege" geht niemand` | ein Weg davor passt schon: Setz ihn ans Ende |

Solange die Kampagne einen Fehler hat, steht sie grau in der Liste des Spiels, und die Liste sagt, welchen. Wovor die Prüfung nur warnt, das ist spielbar; das Spiel schreibt es in
seine ausführliche [Logdatei](logging.md), die du mit `--log-file campaign.log` hinter dem Startbefehl bekommst.

## Weiter

- Was der Spieler am Anfang wählen darf, andere Wege für andere Völker, und eine Geschichte mit Entscheidungen und mehreren Enden: [`campaign-start-guide.de.md`](campaign-start-guide.de.md).
- Das ganze Format: [`design/campaign.md`](design/campaign.md) (englisch); Abschnitt 18 sagt, was diese Version spielt und was später kommt (eigene Bilder, Schiffe, die zur nächsten Karte mitkommen).
  Ein Editor, der JSON Schema kennt, hilft beim Tippen: Schreib oben `"$schema": "campaign.schema.json"` und leg
  [diese Datei](design/campaign-format/campaign.schema.json) neben deine.
- Wenn Ziele und Ereignisse nicht reichen, kann ein Skript rechnen: [`modding/scripts.de.md`](modding/scripts.de.md).
- Das Werkzeug: [`tools/campaign.md`](tools/campaign.md) (englisch).
- **Um sie weiterzugeben:** `openmoo2-tool campaign pack two-roads two-roads.omcampaign` macht eine Datei daraus. Zieh sie ins Fenster des Remakes oder leg sie unverändert in den Ordner `campaigns` ([mehr](campaign-start-guide.de.md#15-gib-sie-weiter)). Eine
  Kampagne, die schon läuft, behält die Dateien, mit denen sie begonnen hat, auch wenn du deine änderst.

## Wie lang ein Text sein darf

- **Ein Titel** (der Kampagne und einer Karte): eine Zeile mit höchstens 60 Zeichen. Ein längerer wird mit "..." gezeigt, ein leerer ist eine Überschrift ohne Worte. `campaign check` warnt bei beidem.
- **Die Beschreibung** der Kampagne: Etwa 380 Zeichen stehen in der Liste; den Rest öffnet der Spieler mit R oder einem Klick. Zeilenumbrüche bleiben.
- **Eine Seite der Führung** fasst sechs Zeilen. Schreibe so, dass sie passt; machen die eingesetzten Namen für `{ruler}`, `{race:N}` oder `{technology:N}` sie länger, geht das Fenster hinter "Weiter" mit einem zweiten Stück weiter. Zeilenumbrüche bleiben.
- **Der Name eines Ortes** hat höchstens 14 Zeichen; Namen von Herrschern und Schiffsentwürfen werden auf ihre Felder gekürzt.
