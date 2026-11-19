# KieseMusic Vocal Push

Vocal-Kompressor als VST3 (Windows/macOS) und AU (macOS), dazu eine Standalone-App. Das Bedienkonzept orientiert sich an „One-Knob“-Vocal-Kompressoren wie Gain Reduction Deluxe. Der Algorithmus ist eine eigene Entwicklung und keine Kopie.

## Regler

| Regler | Funktion |
|---|---|
| **PUSH** | Kompressionsintensität 0–100 %. Threshold (−6 … −36 dBFS), Ratio (1:1 … 12:1) und Attack (3 … 0,5 ms) sind intern gekoppelt. Release ist programmabhängig (50 ms … 650 ms, je nachdem wie lange und wie stark komprimiert wird). Ein Teil der Pegelreduktion wird automatisch ausgeglichen. |
| **GAIN** | Make-up-Gain (−12 … +24 dB). Mehr Gain bedeutet gleichzeitig mehr Sättigung (weich, leicht asymmetrisch, also 2. + 3. Harmonische). |
| **BODY** | Low-Shelf bei 120 Hz nach der Kompression, bis +9 dB. |
| **MIX** | Dry/Wet für Parallelkompression. |
| **LOFI** | Telefon-/Bandpass-Sound (ca. 400 Hz – 3,2 kHz) im Wet-Signal, Umschaltung ohne Klicks. |

Weitere Eigenschaften:
- Sidechain-Hochpass bei 150 Hz (24 dB/Okt.), damit Plosive und Bässe die Kompression nicht auslösen
- Stereo-gelinkte Regelung
- 2-fach-Oversampling (linearphasig, Latenz wird dem Host gemeldet)
- GR-Meter mit Peak-Hold und Clip-Anzeige
- 10 Factory-Presets und eigene Presets (Button **SAVE**, gespeichert unter `Dokumente/KieseMusic/Vocal Push Presets`)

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

- **Logo:** euer Logo als `Assets/logo.png` speichern (PNG mit transparentem Hintergrund, ca. 300 × 60 px) und neu bauen. Ohne Logo erscheint der Schriftzug „KIESEMUSIC“.
- **Farben:** in `Source/PluginEditor.h` im Block `kmTheme`. Der Akzent ist aktuell Gold `#F2B632`.
- **Klang:** alle Kennwerte stehen in `Source/KMVocalCompressor.h` (`thresholdFor`, `ratioFor`, Attack/Release in `process`).
- **Presets:** `factoryPresets()` in `Source/PluginProcessor.cpp`.

## DSP-Test ohne DAW

```bash
cd tests && g++ -O2 -std=c++17 dsp_test.cpp -I../Source -o dsp_test && ./dsp_test
```

## Hinweise

VST ist eine Marke der Steinberg Media Technologies GmbH. Für den kommerziellen Vertrieb gelten die JUCE-Lizenzbedingungen (kostenlos bis zu einem bestimmten Umsatz) und das Steinberg-VST3-Lizenzabkommen.
