# KieseMusic Vocal Push v3

Vocal-Channelstrip als VST3 (Windows/macOS) und AU (macOS), dazu eine Standalone-App. Der Algorithmus ist eine eigene Entwicklung.

## Seite VOCAL CHAIN (alle Module, Signalfluss von links nach rechts)

**CLEAN UP** (mit Power-Schalter)
- **Input Rider** mit zwei Fadern: *Lift Quiet Syllables* macht leise Silben lauter, *Tame Loud Syllables* macht laute Silben leiser. Eine Live-Kurve zeigt den Rider.
- **De-Esser**: dynamisches High-Shelf, mit Arbeitsanzeige
- **De-Harsh**: dynamischer Resonanz-Unterdrücker mit 40 Bändern (1–15 kHz), bis -18 dB
- **De-Reverb**: nimmt Raumklang heraus. Arbeitet in 4 Bändern und kürzt die Ausklänge, der Direktschall bleibt.

**MAIN**
- **PUSH**: Upward- und Downward-Kompression mit Lookahead, verzerrungsfrei
- **GAIN** · **TONE** (Warm bis Air) · **BODY** (-100 = Boxiness/Dröhnen raus, +100 = Fülle) · **MIX** · **LIMITER**
- GR-Meter (Upward und Downward), IN/OUT

**COLOR** (mit Power-Schalter)
- **Saturation**: Tape · Tube · Console · Crunch · Pop Edge (moderne Pop-Schärfe)
- **LOFI**: Phone · Radio · Haunted Radio · Distant Void · Comms (Funk mit Squelch am Phrasenende)
- **Doubler**

**SPACE** (mit Power-Schalter)
- **Delay**: Stereo · Ping-Pong · Wide · Dub · Tape · Slapback. Synchron zum Tempo, mit Feedback, Mix, Ducking und Width.
- **Reverb**: Room · Plate · Hall · Chamber · Cathedral, mit Size, Mix und Ducking

## Seite CREATIVE (alle Fader starten auf 0)
- **Wide Sub-Octave**: eine Oktave tiefer, die Formanten bleiben (PSOLA). Breit verteilt, Filter 200 Hz – 4,5 kHz.
- **Kinderchor**: 6 Stimmen eine Oktave höher, die Formanten werden nur leicht angehoben. Jede Stimme glättet ihre Tonhöhe selbst und folgt so nicht jedem Wackler.
- **Breathing Stereo**: der Hauchanteil der Stimme wird spektral nachgebildet und breit verteilt
- **Spectral Freeze**: gehaltene Vokale werden automatisch eingefroren und schweben weiter
- **Reverse Hall**: Rückwärtshall, der zum Wortanfang endet (1/2, 1/4, 1/8). Latenz entsteht nur, wenn er aktiv ist.
- **Stadium Chant**: 16 Stimmen in Unisono und eine Oktave tiefer, mit Stadion-Raum

Light-/Dark-Mode über das Symbol oben rechts. Das Fenster ist frei skalierbar. 27 Factory-Presets und eigene Presets (SAVE).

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
