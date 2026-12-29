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
    const juce::Colour cBg (0xff15161a), cPanel (0xff1d1f25), cText (0xffe9e6df), cDim (0xff8b8f99), cGold (0xffe0b45a), cOrange (0xffe08a3c);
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
    struct NoDoc { juce::MemoryBlock saveOverrides() { return {}; } void loadOverrides (const void*, size_t) {} void setOverride (double, double, int) {} void clearOverrides (double, double) {} void setMode (int) {} int getMode() const { return 0; } std::atomic<int> detectedFull { 0 }, detectedTotal { 0 }; std::atomic<bool> anyGrid { false }; bool liveProgress (float&, int&, int&, int&) { return false; } };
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
       #if KM_HAS_LOGO
        logo = juce::ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
       #endif
        setSize (580, 345);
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

        // Fortschritt der Analyse: Balken mit Prozent und aktuellem Schritt
        auto progRow = r.removeFromTop (30).toFloat();     // Platz bleibt immer reserviert, damit nichts springt
        if (proc.bound() && analysing)
        {
            auto row = progRow;
            const juce::String step = phaseNow == 0 ? kmlang::tr ("Reading audio", "Lese Audio")
                                    : phaseNow == 1 ? kmlang::tr ("Detecting chords", "Erkenne Akkorde")
                                                    : kmlang::tr ("Detecting song parts", "Erkenne Songteile");
            juce::String txt = kmlang::tr ("Analysing … ", "Analysiere … ") + juce::String (juce::roundToInt (shownProg * 100.0f)) + " %  ·  " + step;
            if (totalSrc > 1) txt << "  ·  " << juce::String (doneSrc) << " / " << juce::String (totalSrc) << kmlang::tr (" recordings", " Aufnahmen");
            txt << kmlang::tr ("  ·  please wait", "  ·  bitte warten");
            g.setColour (cGold); g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText (txt, row.removeFromTop (15), juce::Justification::centredLeft);
            auto bar = row.reduced (0, 4);
            g.setColour (cPanel); g.fillRoundedRectangle (bar, 4.0f);
            auto fill = bar.withWidth (juce::jmax (8.0f, bar.getWidth() * shownProg));
            g.setGradientFill (juce::ColourGradient (cGold, fill.getX(), 0, cOrange, fill.getRight(), 0, false));
            g.fillRoundedRectangle (fill, 4.0f);
            {   // wandernder Glanz: zeigt, dass gerade gerechnet wird
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (fill.toNearestInt());
                const float w = 60.0f, x = fill.getX() - w + std::fmod (shimmer, fill.getWidth() + w);
                g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.0f), x, 0, juce::Colours::white.withAlpha (0.0f), x + w, 0, false));
                juce::ColourGradient cg (juce::Colours::white.withAlpha (0.0f), x, 0, juce::Colours::white.withAlpha (0.0f), x + w, 0, false);
                cg.addColour (0.5, juce::Colours::white.withAlpha (0.35f));
                g.setGradientFill (cg);
                g.fillRect (juce::Rectangle<float> (x, fill.getY(), w, fill.getHeight()));
            }
        }

        // Status
        juce::String status; juce::Colour sc = cDim;
        if (! proc.bound()) { status = kmlang::tr ("Not loaded via ARA – in Reaper, insert it as an ARA effect on the chord track (FX list: \"ARA\").", "Nicht über ARA geladen – in Reaper als ARA-Effekt auf die Akkord-Spur legen (FX-Liste: \"ARA\")."); sc = cOrange; }
        else if (tl.state == 0) status = kmlang::tr ("Waiting for audio from the chord track …", "Warte auf Audio der Akkord-Spur …");
        else if (tl.state == 1 || analysing) { status = tl.segs.empty() ? kmlang::tr ("Chords will appear when the analysis is finished.", "Die Akkorde erscheinen, sobald die Analyse fertig ist.")
                                                              : kmlang::tr ("Showing the previous result until the new analysis is finished.", "Bis die neue Analyse fertig ist, wird das bisherige Ergebnis gezeigt."); sc = cDim; }
        else { status = kmlang::tr ("Ready ✓  ", "Bereit ✓  ") + juce::String ((int) tl.segs.size()) + kmlang::tr (" sections", " Abschnitte")
                        + (tl.trackName.isNotEmpty() ? kmlang::tr ("  ·  track: ", "  ·  Spur: ") + tl.trackName : juce::String())
                        + kmlang::tr ("  ·  sent to Vocal Mix Designer (BEAT mode)", "  ·  wird an Vocal Mix Designer weitergegeben (Modus BEAT)"); sc = juce::Colour (0xff7fd18b); }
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
            mode = d->getMode(); detFull = d->detectedFull.load(); detTotal = d->detectedTotal.load(); grid = d->anyGrid.load();
        }
        for (int i = 0; i < 3; ++i) { modeBtn[(size_t) i].setToggleState (i == mode, juce::dontSendNotification); modeBtn[(size_t) i].setEnabled (proc.bound()); }
        repaint();
    }
    CDProcessor& proc;
    kmchord::Timeline tl;
    juce::Rectangle<float> barArea;
    double ph = -1;
    std::array<juce::TextButton, 3> modeBtn;
    int mode = 0, detFull = 0, detTotal = 0; bool grid = false;
    bool analysing = false; float shownProg = 0, shimmer = 0; int phaseNow = 0, doneSrc = 0, totalSrc = 0;
    juce::Image logo;
    juce::TooltipWindow tips { this, 600 };
};

juce::AudioProcessorEditor* CDProcessor::createEditor() { return new CDEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CDProcessor(); }
