// Chord Detector – kleines Begleit-Plugin für "Vocal Mix Designer" (früher Vocal Push)
// Kommt per ARA auf die Akkord-Spur, erkennt dort im Hintergrund die Akkorde und gibt sie an das
// große Plugin weiter (BEAT-Modus über ARA). Der Ton der Akkord-Spur bleibt unverändert.
#include <JuceHeader.h>
#include "CDAra.h"
#include "../KMLang.h"
#if KM_HAS_LOGO
 #include "BinaryData.h"
#endif

namespace
{
    const juce::Colour cBg (0xff15161a), cPanel (0xff1d1f25), cText (0xffe9e6df), cDim (0xff8b8f99), cGold (0xffe0b45a), cOrange (0xffe08a3c), cMint (0xff7fd1c4);
}

class CDProcessor : public juce::AudioProcessor
                  #if JucePlugin_Enable_ARA
                  , public juce::AudioProcessorARAExtension
                  #endif
{
public:
    CDProcessor() : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                     .withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}

    const juce::String getName() const override { return "Chord Detector"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    // manuelle Akkord-Korrekturen zusätzlich im Plugin-Zustand sichern (falls der Host das ARA-Archiv nicht speichert)
    void getStateInformation (juce::MemoryBlock& mb) override { if (auto* d = document()) mb = d->saveOverrides(); else mb = pendingState; }
    void setStateInformation (const void* data, int size) override
    {
        pendingState = juce::MemoryBlock (data, (size_t) juce::jmax (0, size));
        if (auto* d = document()) d->loadOverrides (data, (size_t) juce::jmax (0, size));
    }
   #if JucePlugin_Enable_ARA
    void didBindToARA() noexcept override
    {
        if (pendingState.getSize() > 8)
            if (auto* d = document()) d->loadOverrides (pendingState.getData(), pendingState.getSize());
    }
   #endif
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto o = l.getMainOutputChannelSet();
        return (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo()) && o == l.getMainInputChannelSet();
    }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override
    {
        sr = sampleRate;
       #if JucePlugin_Enable_ARA
        prepareToPlayForARA (sampleRate, samplesPerBlock, getMainBusNumOutputChannels(), getProcessingPrecision());
       #else
        juce::ignoreUnused (samplesPerBlock);
       #endif
    }
    void releaseResources() override
    {
       #if JucePlugin_Enable_ARA
        releaseResourcesForARA();
       #endif
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                playhead = pos->getIsPlaying() ? (double) pos->getTimeInSamples().orFallback (0) / sr : -1.0;
       #if JucePlugin_Enable_ARA
        if (isBoundToARA()) { processBlockForARA (buffer, isRealtime(), getPlayHead()); return; }
       #endif
        juce::ignoreUnused (buffer);   // ohne ARA: Ton einfach durchreichen
    }

    bool bound() const
    {
       #if JucePlugin_Enable_ARA
        return isBoundToARA();
       #else
        return false;
       #endif
    }
   #if JucePlugin_Enable_ARA
    kmcd::Document* document() const
    {
        if (! isBoundToARA()) return nullptr;
        if (auto* dc = getDocumentController())
            return juce::ARADocumentControllerSpecialisation::getSpecialisedDocumentController<kmcd::Document> (dc);
        return nullptr;
    }
   #else
    struct NoDoc { juce::MemoryBlock saveOverrides() { return {}; } void loadOverrides (const void*, size_t) {} void setOverride (double, double, int) {} void clearOverrides (double, double) {} void setMode (int) {} int getMode() const { return 0; } std::atomic<int> detectedFull { 0 }, detectedTotal { 0 }; std::atomic<bool> anyGrid { false }; bool liveProgress (float&, int&, int&, int&) { return false; } struct TI { int phase = 0; float progress = 0; juce::String error; int words = 0; juce::String language; int stage = 1; float secondsLeft = -1; }; TI textInfo() { return {}; } void setTextMode (int) {} int getTextMode() const { return 0; } void loadModel() {} };
    NoDoc* document() const { return nullptr; }
   #endif
    kmchord::Timeline timeline()
    {
       #if JucePlugin_Enable_ARA
        if (auto* d = document()) return d->timeline();
       #endif
        return {};
    }

    std::atomic<double> playhead { -1.0 };
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
private:
    double sr = 48000;
    juce::MemoryBlock pendingState;
};

//==============================================================================
class CDEditor : public juce::AudioProcessorEditor
               #if JucePlugin_Enable_ARA
               , public juce::AudioProcessorEditorARAExtension
               #endif
               , private juce::Timer
{
public:
    explicit CDEditor (CDProcessor& p)
        : AudioProcessorEditor (&p)
        #if JucePlugin_Enable_ARA
        , AudioProcessorEditorARAExtension (&p)
        #endif
        , proc (p)
    {
        const char* en[3] = { "AUTO", "SINGLE TRACK", "FULL SONG" };
        const char* de[3] = { "AUTO", "EINZELSPUR", "KOMPLETTER SONG" };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = modeBtn[(size_t) i];
            b.setButtonText (kmlang::tr (en[i], de[i]));
            b.setClickingTogglesState (false);
            b.setColour (juce::TextButton::buttonColourId, cPanel);
            b.setColour (juce::TextButton::buttonOnColourId, cGold);
            b.setColour (juce::TextButton::textColourOffId, cText);
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            b.onClick = [this, i] { if (auto* d = proc.document()) d->setMode (i); };
            addAndMakeVisible (b);
        }
        modeBtn[0].setTooltip (kmlang::tr ("Detects by itself whether a single instrument or a complete song (drums, vocals) is on the track.",
                                           "Erkennt selbst, ob ein einzelnes Instrument oder ein kompletter Song (mit Drums, Gesang) auf der Spur liegt."));
        modeBtn[1].setTooltip (kmlang::tr ("For clean chord tracks (piano, guitar, pad) – the original detection.", "Für saubere Akkord-Spuren (Piano, Gitarre, Pad) – die bisherige Erkennung."));
        modeBtn[2].setTooltip (kmlang::tr ("For complete songs or instrumentals with drums, bass and vocals.", "Für komplette Songs oder Instrumentals mit Drums, Bass und Gesang."));
        const char* ten[4] = { "OFF", "AUTO", "GERMAN", "ENGLISH" };
        const char* tde[4] = { "AUS", "AUTOMATISCH", "DEUTSCH", "ENGLISCH" };
        for (int i = 0; i < 4; ++i)
        {
            auto& b = textBtn[(size_t) i];
            b.setButtonText (kmlang::tr (ten[i], tde[i]));
            b.setColour (juce::TextButton::buttonColourId, cPanel);
            b.setColour (juce::TextButton::buttonOnColourId, cMint);
            b.setColour (juce::TextButton::textColourOffId, cText);
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            b.onClick = [this, i] { if (auto* d = proc.document()) d->setTextMode (i); };
            addAndMakeVisible (b);
        }
        textBtn[0].setTooltip (kmlang::tr ("Do not detect lyrics.", "Keinen Songtext erkennen."));
        textBtn[1].setTooltip (kmlang::tr ("Detects the lyrics and finds out the language by itself. Everything runs on this computer.", "Erkennt den Songtext und findet die Sprache selbst heraus. Alles läuft nur auf diesem Rechner."));
        textBtn[2].setTooltip (kmlang::tr ("Lyrics are in German. Helps if AUTO picks the wrong language.", "Der Text ist deutsch. Hilft, wenn AUTOMATISCH die falsche Sprache wählt."));
        textBtn[3].setTooltip (kmlang::tr ("Lyrics are in English. Helps if AUTO picks the wrong language.", "Der Text ist englisch. Hilft, wenn AUTOMATISCH die falsche Sprache wählt."));
        loadBtn.setColour (juce::TextButton::buttonColourId, cMint);
        loadBtn.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
        loadBtn.onClick = [this] { if (auto* d = proc.document()) { if (text.phase == 6) d->setTextMode (d->getTextMode()); if (text.phase == 2 || kmcd::lyrics::bestModel() < 0) d->loadModel(); } };
        addChildComponent (loadBtn);
       #if KM_HAS_LOGO
        logo = juce::ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
       #endif
        setSize (600, 428);
        startTimerHz (15);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        r.removeFromTop (26);
        auto row = r.removeFromTop (24);
        row.removeFromLeft (96);
        const int w[3] = { 70, 120, 150 };
        for (int i = 0; i < 3; ++i) { modeBtn[(size_t) i].setBounds (row.removeFromLeft (w[i])); row.removeFromLeft (4); }
        r.removeFromTop (6);
        row = r.removeFromTop (24);
        row.removeFromLeft (96);
        const int v[4] = { 52, 112, 84, 84 };
        for (int i = 0; i < 4; ++i) { textBtn[(size_t) i].setBounds (row.removeFromLeft (v[i])); row.removeFromLeft (4); }
        r.removeFromTop (6 + 34);
        loadBtn.setBounds (r.removeFromTop (34).removeFromRight (190).reduced (0, 4));
    }

    // ein Fortschrittsbalken: Zeile mit Text, darunter der Balken
    void progressRow (juce::Graphics& g, juce::Rectangle<float> row, const juce::String& txt, float p, bool running, juce::Colour a, juce::Colour b)
    {
        g.setColour (running ? a : cDim); g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawFittedText (txt, row.removeFromTop (16).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        auto bar = row.withTrimmedTop (3).withHeight (8);
        g.setColour (cPanel); g.fillRoundedRectangle (bar, 4.0f);
        if (p <= 0.0f && ! running) return;
        auto fill = bar.withWidth (juce::jmax (8.0f, bar.getWidth() * juce::jlimit (0.0f, 1.0f, p)));
        g.setGradientFill (juce::ColourGradient (a.withAlpha (running ? 1.0f : 0.45f), fill.getX(), 0, b.withAlpha (running ? 1.0f : 0.45f), fill.getRight(), 0, false));
        g.fillRoundedRectangle (fill, 4.0f);
        if (! running) return;
        juce::Graphics::ScopedSaveState ss (g);                         // wandernder Glanz: zeigt, dass gerade gerechnet wird
        g.reduceClipRegion (fill.toNearestInt());
        const float w = 60.0f, x = fill.getX() - w + std::fmod (shimmer, fill.getWidth() + w);
        juce::ColourGradient cg (juce::Colours::white.withAlpha (0.0f), x, 0, juce::Colours::white.withAlpha (0.0f), x + w, 0, false);
        cg.addColour (0.5, juce::Colours::white.withAlpha (0.35f));
        g.setGradientFill (cg);
        g.fillRect (juce::Rectangle<float> (x, fill.getY(), w, fill.getHeight()));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (cBg);
        auto r = getLocalBounds().reduced (14);
        g.setColour (cText); g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
        g.drawText ("CHORD DETECTOR", r.removeFromTop (22), juce::Justification::centredLeft);
        if (logo.isValid())   // KieseMusic-Logo oben rechts
            g.drawImage (logo, juce::Rectangle<float> ((float) getWidth() - 14.0f - 72.0f, 5.0f, 72.0f, 34.0f), juce::RectanglePlacement::xRight | juce::RectanglePlacement::yMid);
        else
        {
            g.setColour (cDim); g.setFont (juce::FontOptions (11.0f));
            g.drawText ("KieseMusic", getLocalBounds().reduced (14).removeFromTop (22), juce::Justification::centredRight);
        }
        r.removeFromTop (4);
        {   // Erkennungsart
            auto row = r.removeFromTop (24);
            g.setColour (cDim); g.setFont (juce::FontOptions (11.0f));
            g.drawText (kmlang::tr ("DETECTION", "ERKENNUNG"), row.removeFromLeft (96), juce::Justification::centredLeft);
            row.removeFromLeft (70 + 120 + 150 + 12);
            juce::String info;
            if (mode == 0 && detTotal > 0)
                info = detFull == detTotal ? kmlang::tr ("→ full song", "→ kompletter Song")
                     : detFull == 0 ? kmlang::tr ("→ single track", "→ Einzelspur") : kmlang::tr ("→ mixed", "→ gemischt");
            if (grid && mode != 1) info << (info.isEmpty() ? "" : "  ·  ") << kmlang::tr ("tempo grid", "Tempo-Raster");
            g.drawFittedText (info, row, juce::Justification::centredLeft, 2);
            r.removeFromTop (6);
        }

        {   // Songtext-Erkennung
            auto row = r.removeFromTop (24);
            g.setColour (cDim); g.setFont (juce::FontOptions (11.0f));
            g.drawText (kmlang::tr ("LYRICS", "SONGTEXT"), row.removeFromLeft (96), juce::Justification::centredLeft);
            row.removeFromLeft (52 + 112 + 84 + 84 + 20);
            if (text.words > 0) g.drawFittedText (juce::String (text.words) + kmlang::tr (" words", " Wörter") + (text.language.isNotEmpty() && text.language != "auto" ? kmlang::tr ("  ·  ", "  ·  ") + text.language.toUpperCase() : juce::String()), row, juce::Justification::centredLeft, 1);
            r.removeFromTop (6);
        }

        // Fortschritt: oben Akkorde und Songteile, darunter der Songtext. Der Platz bleibt immer reserviert, damit nichts springt
        const auto progRow = r.removeFromTop (34).toFloat(), textRow = r.removeFromTop (34).toFloat();
        if (proc.bound())
        {
            const juce::String step = phaseNow == 0 ? kmlang::tr ("Reading audio", "Lese Audio")
                                    : phaseNow == 1 ? kmlang::tr ("Detecting chords", "Erkenne Akkorde")
                                                    : kmlang::tr ("Detecting song parts", "Erkenne Songteile");
            juce::String txt = kmlang::tr ("Chords and parts  ", "Akkorde und Songteile  ");
            if (analysing) { txt << juce::String (juce::roundToInt (shownProg * 100.0f)) << kmlang::tr (" %  ·  ", " %  ·  ") << step; if (totalSrc > 1) txt << kmlang::tr ("  ·  ", "  ·  ") << doneSrc << " / " << totalSrc << kmlang::tr (" recordings", " Aufnahmen"); }
            else txt << (tl.state == 2 ? kmlang::tr ("100 %  ·  done", "100 %  ·  fertig") : kmlang::tr ("waiting", "wartet"));
            progressRow (g, progRow, txt, analysing ? shownProg : tl.state == 2 ? 1.0f : 0.0f, analysing, cGold, cOrange);
            juce::String t2 = kmlang::tr ("Lyrics  ", "Songtext  "); float p2 = 0; bool run2 = false;
            switch (text.phase)
            {
                case 0: t2 << kmlang::tr ("off", "aus"); break;
                case 2: t2 << kmlang::tr ("needs the language model once (574 MB, shared with Vocal Architect)", "braucht einmalig das Sprachmodell (574 MB, gilt auch für den Vocal Architect)"); break;
                case 3: t2 << juce::String (juce::roundToInt (text.progress * 100.0f)) << kmlang::tr (" %  ·  ", " %  ·  ") << kmlang::tr ("Downloading language model", "Lade Sprachmodell"); p2 = text.progress; run2 = true; break;
                case 4:
                    t2 << juce::String ((int) std::floor (shownText * 100.0f)) << kmlang::tr (" %  ·  ", " %  ·  ")
                       << (text.stage == 0 ? kmlang::tr ("Detecting the language", "Erkenne die Sprache") : kmlang::tr ("Listening to the vocals", "Höre auf den Gesang"));
                    if (text.stage == 1)
                    {
                        if (text.secondsLeft < 0) t2 << kmlang::tr ("  ·  estimating time", "  ·  schätze die Dauer");
                        else if (text.secondsLeft < 60) t2 << kmlang::tr ("  ·  less than a minute left", "  ·  noch unter einer Minute");
                        else { const int mi = juce::roundToInt (text.secondsLeft / 60.0f); t2 << kmlang::tr ("  ·  about ", "  ·  noch ca. ") << mi << kmlang::tr (" min left", " Min."); }
                    }
                    p2 = shownText; run2 = true; break;
                case 5: t2 << kmlang::tr ("100 %  ·  done", "100 %  ·  fertig") << (text.words == 0 ? kmlang::tr (", no vocals found", ", kein Gesang gefunden") : juce::String()); p2 = 1.0f; break;
                case 6: t2 << text.error; break;
                default: t2 << kmlang::tr ("waiting", "wartet"); break;
            }
            const bool btn = text.phase == 2 || text.phase == 6;
            progressRow (g, btn ? textRow.withTrimmedRight (200.0f) : textRow, t2, p2, run2, cMint, juce::Colour (0xff5d8fd1));
        }

        // Status
        juce::String status; juce::Colour sc = cDim;
        if (! proc.bound()) { status = kmlang::tr ("Not loaded via ARA – in Reaper, insert it as an ARA effect on the chord track (FX list: \"ARA\").", "Nicht über ARA geladen – in Reaper als ARA-Effekt auf die Akkord-Spur legen (FX-Liste: \"ARA\")."); sc = cOrange; }
        else if (tl.state == 0) status = kmlang::tr ("Waiting for audio from the chord track …", "Warte auf Audio der Akkord-Spur …");
        else if (tl.state == 1 || analysing) { status = tl.segs.empty() ? kmlang::tr ("Chords will appear when the analysis is finished.", "Die Akkorde erscheinen, sobald die Analyse fertig ist.")
                                                              : kmlang::tr ("Showing the previous result until the new analysis is finished.", "Bis die neue Analyse fertig ist, wird das bisherige Ergebnis gezeigt."); sc = cDim; }
        else { status = kmlang::tr ("Ready ✓  ", "Bereit ✓  ") + juce::String ((int) tl.segs.size()) + kmlang::tr (" sections", " Abschnitte")
                        + (tl.trackName.isNotEmpty() ? kmlang::tr ("  ·  track: ", "  ·  Spur: ") + tl.trackName : juce::String())
                        + kmlang::tr ("  ·  sent to Vocal Mix Designer and Session Director", "  ·  geht an Vocal Mix Designer und Session Director"); sc = juce::Colour (0xff7fd18b); }
        g.setColour (sc); g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText (status, r.removeFromTop (30), juce::Justification::centredLeft, 2);

        // aktueller Akkord groß
        auto mid = r.removeFromTop (78);
        g.setColour (cPanel); g.fillRoundedRectangle (mid.toFloat(), 8.0f);
        int now = -1, nowQ = 0;
        for (auto& sg : tl.segs) if (ph >= sg.start && ph < sg.end) { now = sg.chord; nowQ = sg.quality; break; }
        g.setColour (now >= 0 ? cGold : cDim); g.setFont (juce::FontOptions (40.0f, juce::Font::bold));
        g.drawText (kmchord::chordName (now, nowQ), mid.removeFromLeft (190), juce::Justification::centred);
        g.setColour (cDim); g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText (kmlang::tr ("Current chord at the playback position.\nIn the main plugin choose HARMONY mode CHORD DETECTOR.", "Aktueller Akkord an der Abspielposition.\nIm großen Plugin unter HARMONIE den Modus CHORD DETECTOR wählen."),
                          mid.reduced (10, 6), juce::Justification::centredLeft, 3);
        r.removeFromTop (10);

        // Songteile (Intro, Verse, Chorus …) über der Akkord-Zeitleiste
        auto partRow = r.removeFromTop (20).toFloat();
        r.removeFromTop (2);
        // Zeitleiste (ganzer Song) – Klick auf einen Akkord = korrigieren
        auto bar = r.removeFromTop (44).toFloat();
        if (! tl.segs.empty() && ! tl.parts.empty())
        {
            const double t0 = tl.segs.front().start, t1 = juce::jmax (t0 + 1.0, tl.segs.back().end);
            auto xOf = [&] (double t) { return partRow.getX() + (float) ((t - t0) / (t1 - t0)) * partRow.getWidth(); };
            for (auto& p : tl.parts)
            {
                const float x0 = juce::jmax (partRow.getX(), xOf (p.start)), x1 = juce::jmin (partRow.getRight(), xOf (p.end));
                if (x1 - x0 < 1.0f) continue;
                juce::Colour c = p.kind == "Chorus" ? cGold : p.kind == "Verse" ? juce::Colour (0xff5d8fd1) : p.kind == "Pre-Chorus" ? juce::Colour (0xff8a7fd1)
                               : p.kind == "Bridge" ? juce::Colour (0xffd16f8a) : (p.kind == "Intro" || p.kind == "Outro") ? juce::Colour (0xff6b707a) : juce::Colour (0xff7fb59a);
                if (p.name.isEmpty()) c = c.withSaturation (0.15f);
                const bool cur = ph >= p.start && ph < p.end;
                g.setColour (c.withAlpha (cur ? 0.95f : 0.6f)); g.fillRoundedRectangle (juce::Rectangle<float> (x0 + 0.5f, partRow.getY(), x1 - x0 - 1.0f, partRow.getHeight()), 3.0f);
                if (x1 - x0 > 26.0f)
                {
                    g.setColour (juce::Colours::black.withAlpha (0.85f)); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                    g.drawFittedText (p.name.isNotEmpty() ? p.name : juce::String ("?"), juce::Rectangle<float> (x0, partRow.getY(), x1 - x0, partRow.getHeight()).toNearestInt(), juce::Justification::centred, 1, 0.6f);
                }
            }
        }
        barArea = bar;
        g.setColour (cPanel); g.fillRoundedRectangle (bar, 6.0f);
        if (! tl.segs.empty())
        {
            const double t0 = tl.segs.front().start, t1 = juce::jmax (t0 + 1.0, tl.segs.back().end);
            auto xOf = [&] (double t) { return bar.getX() + (float) ((t - t0) / (t1 - t0)) * bar.getWidth(); };
            for (auto& s : tl.segs)
            {
                const float x0 = xOf (s.start), x1 = xOf (s.end);
                const bool cur = ph >= s.start && ph < s.end;
                const juce::Colour c = s.chord < 0 ? juce::Colour (0xff4a4d55) : juce::Colour::fromHSV ((float) ((s.chord / 2) % 12) / 12.0f, 0.35f, (s.chord & 1) ? 0.55f : 0.75f, 1.0f);
                g.setColour (c.withAlpha (cur ? 1.0f : 0.7f)); g.fillRect (juce::Rectangle<float> (x0 + 0.5f, bar.getY() + 4, juce::jmax (1.0f, x1 - x0 - 1.0f), bar.getHeight() - 8));
                if (x1 - x0 > 22.0f) { g.setColour (juce::Colours::black.withAlpha (0.8f)); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                                       g.drawFittedText (kmchord::chordName (s.chord, s.quality), juce::Rectangle<float> (x0, bar.getY(), x1 - x0, bar.getHeight()).toNearestInt(), juce::Justification::centred, 1, 0.7f); }
                if (s.manual) { g.setColour (juce::Colours::white); g.fillEllipse (x0 + 3.0f, bar.getY() + 6.0f, 5.0f, 5.0f); }   // von Hand korrigiert
            }
            if (ph >= t0 && ph <= t1) { g.setColour (juce::Colours::white); g.fillRect (xOf (ph) - 1.0f, bar.getY(), 2.0f, bar.getHeight()); }
        }
        else { g.setColour (cDim); g.setFont (juce::FontOptions (11.0f)); g.drawText (kmlang::tr ("(no chords yet)", "(noch keine Akkorde)"), bar, juce::Justification::centred); }
        g.setColour (cDim); g.setFont (juce::FontOptions (10.0f));
        g.drawText (kmlang::tr ("Click a chord to correct it (repeats of the same song part follow)  ·  ● = changed by hand", "Akkord anklicken, um ihn zu korrigieren (gleiche Songteile ziehen mit)  ·  ● = von Hand geändert"), r.removeFromTop (16), juce::Justification::centredLeft);
        // Songtext rund um die Abspielposition
        r.removeFromTop (4);
        auto lyr = r.removeFromTop (40).toFloat();
        g.setColour (cPanel); g.fillRoundedRectangle (lyr, 6.0f);
        if (tl.words.empty())
        {
            g.setColour (cDim); g.setFont (juce::FontOptions (11.0f));
            g.drawText (text.phase == 0 ? kmlang::tr ("(lyrics off)", "(Songtext aus)") : kmlang::tr ("(no lyrics yet)", "(noch kein Songtext)"), lyr, juce::Justification::centred);
        }
        else
        {
            size_t k = 0; while (k + 1 < tl.words.size() && tl.words[k + 1].start <= ph) ++k;
            const bool in = ph >= tl.words[k].start - 0.05 && ph < tl.words[k].start + 4.0;
            juce::AttributedString as; as.setJustification (juce::Justification::centred); as.setWordWrap (juce::AttributedString::byWord);
            const size_t a = k > 5 ? k - 5 : 0, b = juce::jmin (tl.words.size(), a + 15);
            for (size_t i = a; i < b; ++i) as.append (tl.words[i].text + " ", juce::FontOptions (14.0f, in && i == k ? juce::Font::bold : juce::Font::plain), in && i == k ? cMint : i < k ? cDim : cText);
            juce::TextLayout tlay; tlay.createLayout (as, lyr.getWidth() - 20.0f);
            tlay.draw (g, lyr.reduced (10.0f, 2.0f).withSizeKeepingCentre (lyr.getWidth() - 20.0f, juce::jmin (36.0f, tlay.getHeight())));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (tl.segs.empty() || ! barArea.contains (e.position)) return;
        const double t0 = tl.segs.front().start, t1 = juce::jmax (t0 + 1.0, tl.segs.back().end);
        const double t = t0 + (e.position.x - barArea.getX()) / barArea.getWidth() * (t1 - t0);
        const kmchord::Segment* hit = nullptr;
        for (auto& s : tl.segs) if (t >= s.start && t < s.end) { hit = &s; break; }
        if (hit == nullptr) return;
        const auto seg = *hit;
        juce::PopupMenu m, dur, moll;
        for (int r = 0; r < 12; ++r) { dur.addItem (100 + r * 2, kmchord::chordName (r * 2), true, seg.chord == r * 2); moll.addItem (100 + r * 2 + 1, kmchord::chordName (r * 2 + 1), true, seg.chord == r * 2 + 1); }
        m.addSectionHeader (kmlang::tr ("Change chord ", "Akkord ") + kmchord::chordName (seg.chord, seg.quality) + kmlang::tr ("", " ändern"));
        m.addSubMenu (kmlang::tr ("Major", "Dur"), dur); m.addSubMenu (kmlang::tr ("Minor", "Moll"), moll);
        m.addItem (2, kmlang::tr ("No chord", "Kein Akkord"));
        m.addSeparator();
        m.addItem (1, kmlang::tr ("Automatic (as detected)", "Automatisch (wie erkannt)"), seg.manual);
        juce::Component::SafePointer<CDEditor> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (juce::Rectangle<int> (e.getScreenX(), e.getScreenY(), 1, 1)), [safe, seg] (int res)
        {
            if (safe == nullptr || res == 0) return;
            auto* d = safe->proc.document();
            if (d == nullptr) return;
            if (res == 1) d->clearOverrides (seg.start, seg.end);
            else if (res == 2) d->setOverride (seg.start, seg.end, -1);
            else if (res >= 100) d->setOverride (seg.start, seg.end, res - 100);
        });
    }

private:
    void timerCallback() override
    {
        tl = proc.timeline();
        ph = proc.playhead.load();
        if (auto* d = proc.document())
        {
            float p = 0; int ph2 = 0, dn = 0, tot = 0;
            const bool run = d->liveProgress (p, ph2, dn, tot);
            if (run && ! analysing) shownProg = p;
            analysing = run; phaseNow = ph2; doneSrc = dn; totalSrc = tot;
            if (run) shownProg = juce::jmax (shownProg + 0.25f * (p - shownProg), juce::jmin (shownProg, p));   // weich nachlaufen
            shimmer += 7.0f;
            const auto ti = d->textInfo(); const bool same = ti.phase == text.phase; text.phase = ti.phase; text.progress = ti.progress; text.words = ti.words; text.language = ti.language; text.error = ti.error; text.stage = ti.stage; text.secondsLeft = ti.secondsLeft; textMode = d->getTextMode();
            shownText = same && ti.progress >= shownText ? shownText + 0.2f * (ti.progress - shownText) : ti.progress;
            mode = d->getMode(); detFull = d->detectedFull.load(); detTotal = d->detectedTotal.load(); grid = d->anyGrid.load();
        }
        for (int i = 0; i < 3; ++i) { modeBtn[(size_t) i].setToggleState (i == mode, juce::dontSendNotification); modeBtn[(size_t) i].setEnabled (proc.bound()); }
        for (int i = 0; i < 4; ++i) { textBtn[(size_t) i].setToggleState (i == textMode, juce::dontSendNotification); textBtn[(size_t) i].setEnabled (proc.bound()); }
        loadBtn.setVisible (proc.bound() && (text.phase == 2 || text.phase == 6));
        loadBtn.setButtonText (text.phase == 6 ? kmlang::tr ("TRY AGAIN", "NOCHMAL VERSUCHEN") : kmlang::tr ("DOWNLOAD MODEL", "SPRACHMODELL LADEN"));
        repaint();
    }
    CDProcessor& proc;
    kmchord::Timeline tl;
    juce::Rectangle<float> barArea;
    double ph = -1;
    std::array<juce::TextButton, 3> modeBtn;
    std::array<juce::TextButton, 4> textBtn; juce::TextButton loadBtn;
    struct { int phase = 0; float progress = 0; int words = 0; juce::String language, error; int stage = 1; float secondsLeft = -1; } text; float shownText = 0; int textMode = 1;      // phase wie kmcd::Document::TextPhase
    int mode = 0, detFull = 0, detTotal = 0; bool grid = false;
    bool analysing = false; float shownProg = 0, shimmer = 0; int phaseNow = 0, doneSrc = 0, totalSrc = 0;
    juce::Image logo;
    juce::TooltipWindow tips { this, 600 };
};

juce::AudioProcessorEditor* CDProcessor::createEditor() { return new CDEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CDProcessor(); }
