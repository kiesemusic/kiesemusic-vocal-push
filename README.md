# KieseMusic Vocal Push v9

Vocal-Channelstrip als VST3 (Windows/macOS) und AU (macOS), dazu eine Standalone-App. Der Algorithmus ist eine eigene Entwicklung. Design: „Studio Glass“ mit Dark- und Light-Mode.

## Seite VOCAL CHAIN
**OUTPUT** – horizontaler Fader oben im Header: regelt die Summe am Ende der Kette, vor dem Limiter
**BYPASS** – kleiner runder Knopf rechts in den Buttons VOCAL CHAIN und CREATIVE: schaltet das ganze Modul aus, ohne die Seite zu wechseln
**PRESETS** – Factory-Presets, eigene Presets speichern und über „PRESET IMPORTIEREN …“ vorhandene `.kmpreset`-Dateien übernehmen
**MAIN** – PUSH (Upward- und Downward-Kompression mit Lookahead, adaptives Make-up, Anti-Umkipp-Schutz, dezenter Tail Guard) · GAIN · TONE · BODY (bipolar) · MIX · LIMITER · GR-Meter mit NET-Anzeige · IN/OUT
**CLEAN UP** – Input Rider (Lift Quiet / Tame Loud, 15 ms Lookahead) · De-Esser · De-Harsh (40 Bänder, Bereich per Schieber links/rechts in der Grafik eingrenzbar) · BREATH (Atmer leiser/lauter) · DE-POP (Plosive und Mundklicks) · De-Reverb
**COLOR** – SATURATION (Pop Edge mit eigenem De-Esser, Tape, Tube, Console, Crunch), LOFI (Phone, Radio, Distant Void, Comms) und DOUBLER, jeweils in einem eigenen Kästchen mit An/Aus. Die Modi wählst du über Buttons links, die Stärke über den Knob rechts.
**SPACE** – Delay (6 Typen als Kacheln, tempo-synchron, Feedback/Mix/Ducking/Width) · Reverb (Hall, Plate, Room, Chamber, Cathedral als Kacheln, Size/Mix/Ducking)

Die Werte stehen dezent im Knob und werden beim Bewegen oder Überfahren hervorgehoben. Doppelklick setzt den Standardwert.

## Seite CREATIVE (10 Effekte, je mit Solo-Button)
Warm Octave (MONO/WIDE, Low/High Cut per Schieber in der Grafik) · Double Tracks · Kinderchor (Knopf „NOTEN“ öffnet die MIDI-Ansicht der letzten 2 Takte, Grenzlinie per Ziehen auf Halbtöne einrastend) · Stadium Chant · Monster Gang (links -3, rechts -6 Halbtöne) · Vinyl Ghost · Rhythmic Gate (1/4 bis 1/32) · Glide Reverb (sehr weiter Hall, der nach unten gleitet: Länge, Tiefe 0–12 HT, Startpunkt, Glide-Dauer, Low/High Cut per Schieber in der Grafik) · Reverse Hall (ignoriert Atmer, Klicks und den Silbenanfang, richtet sich am eigentlichen Stimmeinsatz aus) · Pitchdown (GO startet den Drift, nach 1/16 bis 2 Takten automatisch zurück auf normal, -1 bis -12 Halbtöne, MAIN oder DUB mit Echo)

Tonhöhenerkennung v8: volle Auflösung, Oktav- und Unteroktav-Prüfung, Entscheidung mit Blick in die Zukunft und weiches Zurücknehmen der Layer bei unsicheren Stellen. Gilt für alle Tonhöhen-Effekte.

Latenz: Sobald ein Tonhöhen-Layer aktiv ist, wird die Stimme um ca. 53 ms verzögert, damit alles exakt aufeinander liegt. Reverse Hall verzögert um seine Länge. Die DAW gleicht beides automatisch aus. Steht alles auf 0, entsteht keine Zusatzlatenz.

## Seite HARMONIC FX (v16, zum Testen)
- **HARMONIC DELAY**: Wiederholungen singen Harmonien passend zum Akkord – links/rechts mit eigenem Notenwert und eigener Stimme, FEST oder RANDOM (1–2 Oktaven), ORBIT kreist um den Kopf.
- **CHORD REVERB**: der Hall singt den Akkord (Dreiklang oder Terz über der Melodie) und gleitet rechtzeitig in den nächsten Akkord – SMOOTH / EPIC / FLOATING, FUTURE, ORBIT.
- Einschalten über die Power-Knöpfe oder "ARA EXTENDED" in Delay/Hall der Vocal Chain. Akkorde am besten vom "Vocal Push Chord Detector".

## v18.4
- Harmonien ohne "Schnitte": die Stücke der KI-Berechnung werden phasengleich und mit längerer Überblendung aneinandergesetzt, Pegel gleitet.

## v18.3
- Harmonien ohne Lautstärke-Einbrüche bei leisen Stellen (Engine bekommt die Lead im Pegel ausgeglichen), weichere Ein-/Aussätze und Konsonanten.
- Neuer Fader KOMPRESSION: VELVET pro Harmonie-Stimme (Verhältnis bleibt), PUSH wirkt nicht mehr auf die Harmonien. Längere Fader außer im Modus TONART.

## v18.2
- Kompressor-Reihenfolge VELVET (Standard), PUSH, OPTO.
- CREATIVE beim Öffnen aus, HARMONY-Modus CHORD DETECTOR als Standard.
- Sänger per Drag & Drop auf die Bühne ziehen. HARMONIE-Vorlagen (eigene speicherbar).

## v17.2
- Harmony Engine rechnet nur noch auf der CPU (GPU-Option entfernt, kein DirectML mehr im Download).
- 7 Plätze pro Reihe: 4 normale Stimmen + 3 Sonderstimmen. Neue Sonderstimmen Kinderchor und Little Boy mit eigenen Figuren.

## v17.1
- CHORD REVERB aufgeräumt: Ausklang gleitet immer mit, Hoch-/Tiefpass als Schieber direkt in der Ton-Grafik (auch beim Delay).
- Deutsche Oberfläche komplett eingedeutscht (inkl. Stimmennamen), Sonderstimmen rechts mit Trennlinie, Mädchen-Figur mit Zöpfen und Teddy.

## v17 (Test)
- Sprache EN/DE unten in der Fußzeile umschaltbar (Standard EN, wird pro Rechner gemerkt; der Chord Detector übernimmt sie nach Neustart der DAW).
- CHORD REVERB komplett neu: ohne Verzug, neue warme Hall-Algorithmen (WARM HALL, CATHEDRAL), großer Akkord (6 Stimmen), Ausklang gleitet mit oder blendet aus, LAGE ENG/WEIT, TIMING AUF DEN AKKORD/VORAUS, Filter.
- HARMONIC DELAY: Tropfen zeigen die Tonhöhe, Notenwert/Stimme direkt in den L/R-Lanes, RANDOM zuerst (Standard), Filter, ORBIT 0,08 Hz.

## Und dann wäre da noch …
eine Faust. Man sollte sie nicht dreimal anklicken.

(Technisch: erkennt mit ca. 1,4 s Vorlauf die Silben, misst Länge und Tonhöhe und ersetzt je nach Intensität einzelne Silben durch einen passenden Rülpser aus 41 Samples, ±2 Halbtöne Toleranz, Round Robin. Samples neu bauen: `python3 tools/make_burps.py <wav-ordner> Assets/burps.bin`.)

## Bauen ohne eigene Entwicklungsumgebung (GitHub, kostenlos)

1. Auf github.com ein kostenloses Konto anlegen → **New repository** (z. B. `kiesemusic-vocal-push`, Private ist ok) → **Create**.
2. Auf der leeren Repo-Seite auf **uploading an existing file** klicken und den **Inhalt** des Ordners `KMVocalPush` hineinziehen (nicht den Ordner selbst) → **Commit changes**.
3. Prüfen, ob die Datei `.github/workflows/build.yml` mit hochgeladen wurde. Ordner mit Punkt am Anfang werden manchmal übersprungen. Falls sie fehlt: **Add file → Create new file**, als Namen `.github/workflows/build.yml` eintippen und den Inhalt der Datei einfügen.
4. Reiter **Actions** öffnen. Der Build startet automatisch und dauert ca. 10–15 Minuten.
5. Den fertigen Lauf anklicken und unten unter **Artifacts** das ZIP für Windows oder macOS herunterladen.

**Installation**
- Windows: den Ordner `KieseMusic Vocal Push.vst3` nach `C:\Program Files\Common Files\VST3\` kopieren.
- macOS: `.vst3` nach `~/Library/Audio/Plug-Ins/VST3/` und `.component` nach `~/Library/Audio/Plug-Ins/Components/` kopieren. Danach einmal im Terminal ausführen (das Plugin ist nicht bei Apple notarisiert):
  `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"KieseMusic Vocal Push.vst3" ~/Library/Audio/Plug-Ins/Components/"KieseMusic Vocal Push.component"`

## Bauen auf dem eigenen Rechner

Voraussetzungen: **CMake ≥ 3.22**, **Git** und ein Compiler:
- Windows: Visual Studio 2022 mit „Desktopentwicklung mit C++“
- macOS: Xcode (inkl. Command Line Tools)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Beim ersten Durchlauf lädt CMake das JUCE-Framework automatisch herunter (einige Minuten). Danach wird das Plugin automatisch in den Plugin-Ordner kopiert:
- Windows: `C:\Program Files\Common Files\VST3\` (dafür die Konsole **als Administrator** starten, sonst liegt die Datei unter `build\KMVocalPush_artefacts\Release\VST3\`)
- macOS: `~/Library/Audio/Plug-Ins/VST3/` bzw. `.../Components/` (AU)

Anschließend in der DAW nach Plugins suchen lassen. „KieseMusic Vocal Push“ erscheint unter **KieseMusic**.

## Anpassen

- **Logo:** liegt unter `Assets/logo.png` (transparentes PNG).
- **Farben:** in `Source/KMGui.h` im Block `col` (Gold `#FFB435`, Orange `#EA7321`, Rot `#C40C0C`).
- **Klang:** DSP in `Source/dsp/` (Dynamik, Color, Space, Kette).
- **Presets:** `factoryPresets()` in `Source/PluginProcessor.cpp`.

## DSP-Test ohne DAW

```bash
cd tests && g++ -O2 -std=c++17 dsp_test.cpp -I../Source/dsp -o dsp_test && ./dsp_test
```

## Hinweise

VST ist eine Marke der Steinberg Media Technologies GmbH. Für den kommerziellen Vertrieb gelten die JUCE-Lizenzbedingungen (kostenlos bis zu einem bestimmten Umsatz) und das Steinberg-VST3-Lizenzabkommen.

## v10 – HARMONY ENGINE (Beta)
Dritte Seite **HARMONY**: echte KI-Stimmen (RVC v2, ONNX) singen zur Leadstimme.
- Stimmen-Ordner wählen (Standard: `Dokumente/KieseMusic Stimmen`) mit `contentvec.onnx` und z. B. `female1.onnx`, `male1.onnx`.
  Frauen (`female…`) landen auf den Plätzen 1–9, Männer auf 10–20.
- Bühne: Sänger ziehen = Stereoposition, Doppelklick = Mitte. Kacheln: an/aus, Level, Oktave, Intervall.
- Modi: ohne Sidechain = Oktave · Beat im Sidechain = Terz/Quinte/Oktave passend zur erkannten Tonart · MIDI = Akkordtöne auf die Stimmen verteilt (hat Vorrang).
- PITCH HUMANIZE (wandernde Intonation, Schleifer abgeschwächt) und TIMING HUMANIZE (Einsatz pro Phrase neu) getrennt.
- Latenz ca. 1,4 s, nur wenn die Engine läuft (wird der DAW gemeldet). Beim Export wird auf die Berechnung gewartet.
- Test: `g++ -O2 -std=c++17 -pthread tests/harmony_test.cpp -ISource/dsp`
- v10.4: Harmonie-Modus wird selbst gewählt (OKTAVE / BEAT (AUDIO) / MIDI), pro Stimme feste MIDI-Note (NOTE 1 = tiefste) oder AUTO,
  Bühne: vorne = lauter, hinten = leiser; Anzeige für Sidechain-Signal und MIDI-Noten; Stimmen-Ordner wird dauerhaft gemerkt
  (`%APPDATA%/KieseMusic/VocalPush_Einstellungen.xml`). Test: `tests/harmony_modes_test.cpp`.
- v10.5: Modus TONART (erste Option): Grundton A–G als Knöpfe, #/b, MAJOR/MINOR → Terz/Quinte/Oktave leitereigen.
  Info-Box oben, Fader unten. Pitch-Humanize deutlich stärker (bis ~±50 Cent, Einschleifen am Tonanfang), Timing-Humanize bis ±70 ms.
  10 Stimmen-Plätze (2 Reihen à 5), Plätze bleiben pro Projekt fest zugeordnet.

## v11 – ARA (Reaper, Cubase, Studio One, Logic)
- Plugin als ARA-Effekt laden (Reaper: Rechtsklick auf das Plugin → "Enable ARA"): Das Plugin liest die Gesangs-Items direkt
  aus dem Projekt und berechnet die Harmonien (Modus TONART/OKTAVE) im Hintergrund – ohne Verzögerung, auch auf schwachen Rechnern.
- Lautstärke/Stereoposition wirken sofort; Tonart, Intervall, Oktave, Humanize oder neue Aufnahme = automatische Neuberechnung.
- Fertige Berechnungen werden zwischengespeichert (`%APPDATA%/KieseMusic/HarmonyCache`, max. 6 GB).
- Statuszeile unter der Bühne: Modus (ARA/ECHTZEIT), was gerade passiert, Prozent, Restzeit, Zeitleiste der Aufnahmen.
- BEAT/MIDI laufen auch im ARA-Modus live (brauchen das Live-Signal).
- v12: FEELING (Weichheit der Tonwechsel beim Erzeugen, Mitte = natürlich) und HUMANIZE (nachträglich, ohne Neuberechnung:
  bis ±50 Cent gleitend + Timing-Versatz in Pausen, jede Stimme eigener Turnus). ARA: Berechnung läuft auch bei HARMONY aus weiter,
  angefangene Berechnungen werden fortgesetzt, die alte Version spielt weiter bis die neue fertig ist, Neuberechnung erst nach Loslassen.
- v12.1: Tastatur unter der Tonartwahl – pro Stimme Töne erlauben/sperren (Klick), Live-Anzeige des gesungenen Tons der ausgewählten
  Stimme, "AUF ALLE"; Stimme an/aus nur über den runden Knopf; HARMONY LEVEL mit Fader-Kennlinie; während Neuberechnung keine alte Version.
- v12.2: FEELING vereinfacht schnelle Verzierungen/Läufe der Lead (Haupttöne + weiche Glides, Lead-Schlenker je nach FEELING),
  Vorhör-Ton beim Klick auf die Tastatur.
- v12.3: Bühne vorne/hinten gleichmäßig in dB verteilt, 4. Fader REVERB+ (Extra-Hall nur auf den Chor), Vorhör-Ton = eigenes Sample
  (Assets/preview.bin, tools/make_preview.py), Solo schaltet die Hauptstimme stumm.
- v13.0: Kompressor-Typ wählbar (PUSH = Standard, OPTO, MULTIBAND – gleich laut kalibriert, weiches Umschalten),
  Harmonie-Modus OKTAVE entfernt (TONART / BEAT / MIDI), HUMANIZE doppelt so stark (bis ±100 Cent, ±70 ms),
  Reverb-Grundwerte Size 68 % / Mix 53 % / Ducking 50 % (Reverb startet aus), feste Reihen: oben alle Frauen-,
  unten alle Männerstimmen, jede Stimme mit eigener Farbe (Kachel, Name, Figur auf der Bühne).
- v13.1: ON/OFF-Schalter für jeden Creative-Effekt (Standard aus, automatisierbar), High Cut bei Warm Octave / Glide Reverb
  bis 100 Hz, Ketten-Doubler nur noch auf der Hauptstimme + eigener DOUBLER-Fader für die Harmonien, MULTIBAND entfernt.
- v13.2: Kompressor-Typ VELVET (wahrnehmungsbasiert, Silben/Zischlaute/Atmer getrennt, Low-End-Dynamic-EQ vor der Regelung,
  Höhen-Resonanz-Reduktion, gleich laut wie PUSH), BEAT-Modus mit neuer Akkord-Erkennung (alle 100 ms, Obertöne
  herausgerechnet, Wechsel rückwirkend exakt) – Harmonien bleiben im gespielten Akkord und gleiten bei Wechseln mit;
  Creative-Karten komplett ausgegraut wenn aus, größere De-Esser/Breath-Anzeigen, Grundwerte: Reverb HALL, FEELING 100 %,
  Tastatur ohne gewählte Stimme neutral.
- v14.0: Neues Begleit-Plugin **Vocal Push Chord Detector** (VST3, ARA): kommt auf die Akkord-Spur, erkennt die Akkorde im
  Hintergrund und gibt die Akkord-Folge (Projektzeit) über `%APPDATA%/KieseMusic/VocalPush_Akkorde.bin` an Vocal Push weiter.
  Vocal Push berechnet BEAT damit jetzt auch über ARA im Hintergrund (kein Echtzeit-Druck). HARMONY startet ausgeschaltet
  (schnelleres Laden); im ARA-Modus wird erst gerechnet, wenn HARMONY einmal eingeschaltet wurde. Windows-Build nur noch VST3.
  Test: `tests/chord_offline_test.cpp` (Akkord-Erkennung offline + Harmonien folgen den Akkorden).
- v14.1: Stimmen mit Namen statt Nummer werden unterstützt (z. B. female_child -> "Female Child", male_stadium -> "Male Stadium");
  Reihenfolge: nummerierte Stimmen zuerst, danach benannte.
- v15.0: 6 Stimmen pro Reihe (ältere Projekte werden übernommen), MONSTER GANG mit Tiefe links/rechts (-1 … -12 HT),
  Modus BEAT heißt jetzt CHORD DETECTOR (Recommended, ?-Anleitung auf Englisch), eigene Bühnenfiguren für Kind,
  Stadionchor (3 Personen) und Kiese (Cap + Tattoos), Stadionchor immer mit breitem Doubler, Tooltips ohne Technik-Details,
  geheime Funktion mittig mit unscharfem Hintergrund, Chord Detector: Akkorde per Klick korrigierbar (wird gespeichert).
