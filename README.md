# KieseMusic Vocal Push v2

Vocal-Channelstrip als VST3 (Windows/macOS) und AU (macOS), dazu eine Standalone-App. Der Algorithmus ist eine eigene Entwicklung.

## Seiten

**MAIN**
- **PUSH**: kombinierte Downward- und Upward-Kompression mit 2 ms Lookahead. Das wirkt wie 0 ms Attack, das Release ist extrem kurz (15–32 ms) mit Hold. Bei 100 % werden die Vocals voll und upfront und bleiben trotzdem verzerrungsfrei (THD im Test 0,000 %).
- **GAIN**: cleanes Make-up
- **TONE**: morpht durch fünf Charaktere: WARM · SMOOTH · NEUTRAL · PRESENCE · AIR
- **BODY**: Low-Shelf bei 120 Hz
- **MIX**: Parallelkompression
- **INPUT RIDER**: gleicht den Pegel vor der Kompression an
- **LIMITER**: Sicherheit bei -0,5 dBFS

**CLEAN-UP**
- **DE-ESSER**: dynamisches High-Shelf ab 4,5 kHz, mit Arbeitsanzeige
- **DE-HARSH**: dynamischer Resonanz-Unterdrücker mit 24 Bändern (1,2–14 kHz). Er senkt nur Resonanzen ab, die aus ihrer spektralen Umgebung herausstechen, und zeigt sie live an.

**COLOR**
- **SATURATION**: Tape · Tube · Console · Crunch · Fuzz, mit automatischem Pegelausgleich
- **LOFI**: Phone · Radio · Megaphone · Vintage · Bitcrush · Destroy. Ein erneuter Klick auf den aktiven Typ schaltet LOFI aus.
- **DOUBLER**: künstliche Doppelung, macht die Stimme breiter

**SPACE**
- **DELAY**: Stereo · Ping-Pong · Wide · Dub · Tape · Slapback. Synchron zum DAW-Tempo (1/1 bis 1/16, punktiert und triolisch), mit Feedback, Mix und Ducking.
- **REVERB**: Room · Plate · Hall · Chamber · Cathedral, mit Size, Mix und Ducking
- **Ducking**: drückt Delay und Hall herunter, solange gesungen wird. In den Pausen blühen sie auf.

Rechts sind immer sichtbar: das GR-Meter (Downward rot/orange nach unten, Upward gold nach oben) sowie IN/OUT-Meter. Kleine Punkte an den Tabs zeigen, welche Module aktiv sind. Das Fenster ist frei skalierbar.

Presets: 24 Factory-Presets (Male, Female, Metal, Rap, FX, Utility) und eigene Presets über **SAVE** (gespeichert unter `Dokumente/KieseMusic/Vocal Push Presets`).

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
