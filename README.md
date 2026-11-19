# KieseMusic Vocal Push v7

Vocal-Channelstrip als VST3 (Windows/macOS) und AU (macOS), dazu eine Standalone-App. Der Algorithmus ist eine eigene Entwicklung. Design: „Studio Glass“ mit Dark- und Light-Mode.

## Seite VOCAL CHAIN
**OUTPUT** – horizontaler Fader oben im Header: regelt die Summe am Ende der Kette, vor dem Limiter
**MAIN** – PUSH (Upward- und Downward-Kompression mit Lookahead) · GAIN · TONE · BODY (bipolar) · MIX · LIMITER · GR-Meter · IN/OUT
**CLEAN UP** – Input Rider (Lift Quiet / Tame Loud, 15 ms Lookahead) · De-Esser · De-Harsh (40 Bänder) · De-Reverb
**COLOR** – SATURATION (Pop Edge mit eigenem De-Esser, Tape, Tube, Console, Crunch), LOFI (Phone, Radio, Distant Void, Comms) und DOUBLER, jeweils in einem eigenen Kästchen mit An/Aus. Die Modi wählst du über Buttons links, die Stärke über den Knob rechts.
**SPACE** – Delay (6 Typen als Kacheln, tempo-synchron, Feedback/Mix/Ducking/Width) · Reverb (Hall, Plate, Room, Chamber, Cathedral als Kacheln, Size/Mix/Ducking)

Die Werte stehen dezent im Knob und werden beim Bewegen oder Überfahren hervorgehoben. Doppelklick setzt den Standardwert.

## Seite CREATIVE (12 Effekte, alle Fader starten auf 0, je mit Solo-Button)
Warm Octave · Double Tracks · Kinderchor · Stadium Chant · Monster Gang (links -3, rechts -6 Halbtöne) · Growl Layer · Velvet Pad · Vinyl Ghost · Granular Shimmer · Rhythmic Gate (1/4 bis 1/32, bei 100 % nur noch gegatet) · Telephone Throw (1/2, 1/4, 1/8) · Reverse Hall (1 Takt bis 1/8, schwillt rückwärts an und geht nahtlos in die Phrase über)

Latenz: Sobald ein Tonhöhen-Layer aktiv ist, wird die Stimme um ca. 32 ms verzögert, damit alles exakt aufeinander liegt. Reverse Hall verzögert um seine Länge. Die DAW gleicht beides automatisch aus. Steht alles auf 0, entsteht keine Zusatzlatenz.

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
