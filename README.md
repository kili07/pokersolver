# Pokersolver

Solver, Hand-Analyse und Trainer für No-Limit Hold'em in einem Programm, für Windows, macOS und Linux. Alles rechnet auf dem eigenen Rechner, nichts geht ins Internet.

![Solver mit Range-Matrix, Strategie und Setzgrößen](bilder/solver.png)

## Herunterladen

Es muss nichts installiert werden. Datei laden, starten, das Programm öffnet sich im Browser.

| System | Datei | So geht es |
|---|---|---|
| Windows 10 und 11 | [Pokersolver-Windows.exe](https://github.com/kili07/pokersolver/releases/latest/download/Pokersolver-Windows.exe) | Doppelklick. Warnt Windows: „Weitere Informationen“, dann „Trotzdem ausführen“ |
| macOS 12 und neuer | [Pokersolver-macOS.zip](https://github.com/kili07/pokersolver/releases/latest/download/Pokersolver-macOS.zip) | Entpacken und öffnen, siehe [Hinweis für den Mac](#hinweis-für-den-mac) |
| Linux | [Pokersolver-Linux-x64.tar.gz](https://github.com/kili07/pokersolver/releases/latest/download/Pokersolver-Linux-x64.tar.gz) | Entpacken, dann Doppelklick auf `pokersolver`. In den Einstellungen gibt es einen Knopf „Ins Startmenü eintragen“ |
| Linux ARM, zum Beispiel Raspberry Pi 4 und neuer | [Pokersolver-Linux-arm64.tar.gz](https://github.com/kili07/pokersolver/releases/latest/download/Pokersolver-Linux-arm64.tar.gz) | Entpacken und im Terminal mit `./pokersolver` starten |

Zum Beenden gibt es links unten einen Knopf. Den Browser-Tab zu schließen reicht nicht, das Programm läuft dann weiter. Ab einer Fensterfläche von 1280 x 640 Pixeln passt jede Seite ohne Scrollen ins Fenster, kleinere Fenster und Handys scrollen.

Ohne eigene Hände ausprobieren: [20.000 Probehände](https://github.com/kili07/pokersolver/raw/main/Probeh%C3%A4nde/20.000%20Probeh%C3%A4nde.zip) laden und in der Übersicht importieren. Sie sind ausgedacht und stammen aus keinem echten Spiel.

**Beim Spielen beenden.** Das Programm ist zum Lernen nach dem Spiel da. GGPoker verlangt seit Oktober 2026, dass fremde Poker-Programme ganz geschlossen sind, bevor der Client startet. Hilfe während des Spiels verbieten auch die anderen Räume.

### Hinweis für den Mac

Die App ist nicht bei Apple registriert, das kostet im Jahr 99 Dollar. Deshalb meldet macOS beim ersten Start, „Pokersolver“ sei nicht geöffnet worden. Klicke auf „Fertig“, nicht auf „In den Papierkorb legen“. Öffne dann Systemeinstellungen, Datenschutz & Sicherheit und klicke ganz unten auf „Dennoch öffnen“. Danach startet die App normal.

Ohne diesen Umweg geht es im Programm Terminal, mit diesen drei Zeilen:

```
curl -LO https://github.com/kili07/pokersolver/releases/latest/download/Pokersolver-macOS.zip
unzip -oq Pokersolver-macOS.zip
open Pokersolver.app
```

Die App liegt danach in deinem Benutzerordner. Du kannst sie in den Ordner Programme ziehen.

## Was es kann

**Eigene Hände auswerten**
- Import von GGPoker, PokerStars, Winamax, 888poker, PartyPoker, WPN und Ignition/Bovada, als Textdatei, Zip, ganzer Ordner oder eingefügter Text
- Jede eigene Entscheidung wird gegen eine Solver-Lösung geprüft, vor und nach dem Flop, auch mit mehreren Spielern
- Urteil je Zug: richtig, knapp oder falsch, mit Verlust in bb, besserem Zug und den Ranges beider Seiten
- Tempo: 20.000 Hände in rund 10 Minuten auf einem Laptop mit Ryzen 5 5500U, dabei sind die Preflop-Tabellen schon mitgerechnet
- Übersicht mit Verlauf, auch ohne Rake, All-in-bereinigt und ohne deine Fehler, dazu Statistik nach Position, Blinds, Startklasse, Tag und Monat
- Jede Hand Zug für Zug am Tisch nachspielen, mit Notiz und Markierung
- Leaks: in welchen Lagen du auf Dauer am meisten verlierst und in welche Richtung

![Übersicht mit Verlauf und den teuersten Fehlern](bilder/uebersicht.png)

![Eine Hand Zug für Zug, mit Urteil, besserem Zug und Range](bilder/hand.png)

**Aus Fehlern lernen**
- Eigene Fehler kommen als Übung wieder, in wachsenden Abständen
- Preflop abfragen, nach Position, Stack und Situation
- Ranges aus dem Kopf malen und mit der Lösung vergleichen
- Ganze Hände gegen den Solver spielen, mit Bewertung jeder Aktion, auch gegen eine selbst gerechnete Lösung
- Fortschritt je Übung und Lage

![Übung aus einem eigenen Fehler](bilder/ueben.png)

**Solver**
- Heads-up nach dem Flop genau bis zu einem gewählten Abstand vom Optimum (Discounted CFR, Farb-Isomorphie, 16-Bit-Speicher)
- Ranges nach Position laden (Tisch, Stacks, Raise-, 3-Bet-, 4-Bet- oder Limp-Pot, wer raist, wer mitgeht) und in zwei großen Matrizen anpassen: malen, Gewichte, Gruppen, beste x Prozent, einzelne Farben, Text, Rückgängig
- Freie Einsatzgrößen je Straße und Spieler, auch nur an einer Stelle, Donk-Bets, Raises, All-in-Regeln, Rake
- Strategie, EV, Equity, EQR, Range, Kategorien, Blocker, Equity-Verlauf, Vergleich aller Turn- und River-Karten, Filter nach Farben
- Strategien festlegen (Node Locking) mit EV vorher und nachher, speichern, laden, genauer rechnen
- Die Range jeder Stelle oder jeder Aktion kopieren, speichern oder weiterbearbeiten
- Flop-Report über 25 bis alle 1755 Flops, mit Gruppen, Filtern und CSV

**Preflop**
- Tabellen für 2 bis 9 Spieler und 8 bis 220 bb, eigene Stacks, Antes, Rake, Einsatzgrößen, Push oder Fold
- Alle Positionen und Gegner im Vergleich, vom Flop direkt weiter in den Solver
- ICM mit Preisgeldern und ICM-Rechner

**Equity-Rechner** für 2 bis 9 Ranges mit Board, toten Karten, Treffern und Equity je Hand. Dazu eine Sammlung eigener Ranges und ein Rechner für Pot Odds, Verteidigung und Outs.

## Wie genau ist das?

- Der Solver für zwei Spieler ist gegen Spiele mit bekannter Lösung geprüft und misst seinen Abstand zum Optimum selbst.
- Push oder Fold zu zweit mit 10 bb: gerechnet 58,2 % Push und 37,4 % Call, veröffentlicht sind 58,3 % und 37,4 %.
- Die Hand-Analyse rechnet schneller und gröber: die aktuelle Straße mit allen Händen, spätere Straßen über Stichproben und Handklassen. Ein Zug gilt erst als falsch, wenn die Mehrheit aus bis zu drei Rechnungen das bestätigt. Für einzelne wichtige Hände gibt es den Knopf „Im Solver genau rechnen“.
- Bei drei und mehr Spielern gibt es keine beweisbar richtige Lösung. Vor dem Flop kommen die Werte für das spätere Spiel aus einem angepassten Modell. Nimm beides als gute Richtung.

## Grenzen

- Der Import ist mit echten Dateien aller genannten Räume geprüft. Manche Hände aus sehr alten PartyPoker-Dateien fehlen, weil dort ein neuer Spieler ohne Platz und Stack steht. Das Programm zeigt beim Import, wie viele Hände es überspringt.
- Jede Version läuft vor der Veröffentlichung auf Rechnern von GitHub mit Windows, macOS (Apple-Chip und Intel) und Linux (x64 und ARM): Import, Bewertung, Solver, Speichern und Neustart. Durchgeklickt ist die Oberfläche unter Linux mit Chrome und Firefox. In Safari 27 ist automatisch geprüft, dass alle Seiten ohne Fehler laden und ins Fenster passen.
- Nur No-Limit Hold'em. Omaha und Short Deck werden beim Import übersprungen.
- Der genaue Solver braucht viel Arbeitsspeicher. Das Formular zeigt vorher, wie viel, und schlägt passende Größen vor.

## Wo die Daten liegen

| System | Ordner |
|---|---|
| Linux | `~/.local/share/Pokersolver` |
| Windows | `%LOCALAPPDATA%\Pokersolver` |
| macOS | `~/Library/Application Support/Pokersolver` |

Mit `--data ORDNER` geht auch ein anderer Ort. Weitere Schalter: `--port N`, `--no-browser`, `--version`.

## Selbst bauen

```
./bauen.sh          nur für diesen Rechner, braucht g++ ab 11 oder clang++ ab 14
./bauen.sh alle     für alle Systeme, braucht Zig (pip install ziglang)
./bauen.sh test     baut und startet die Tests
```

Aufbau: `engine/src` Rechenkern, Server und Datenbank in C++20, `web` Oberfläche ohne Framework, `engine/tests` Tests.

## Lizenz

Der Pokersolver steht unter der [MIT-Lizenz](LICENSE). Er ist nach veröffentlichten Verfahren neu geschrieben.

Darin stecken fremde Teile: SQLite (gemeinfrei), die Schrift Archivo (SIL Open Font License), Zeichen von Lucide (ISC), die Laufzeit musl in den Linux-Programmen (MIT) und MinGW-w64 im Windows-Programm (ZPL). Die Lizenztexte liegen in `web/lizenzen` und stehen im Programm unter Einstellungen.

Das Programm gehört zu keinem Pokerraum. GGPoker, PokerStars und die anderen Namen gehören ihren Inhabern.
