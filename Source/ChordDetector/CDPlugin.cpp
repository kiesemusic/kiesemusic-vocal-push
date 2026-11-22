// Vocal Push Chord Detector – kleines Begleit-Plugin für "KieseMusic Vocal Push"
// Kommt per ARA auf die Akkord-Spur, erkennt dort im Hintergrund die Akkorde und gibt sie an das
// große Plugin weiter (BEAT-Modus über ARA). Der Ton der Akkord-Spur bleibt unverändert.
#include <JuceHeader.h>
#include "CDAra.h"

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

    const juce::String getName() const override { return "Vocal Push Chord Detector"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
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
    kmchord::Timeline timeline()
    {
       #if JucePlugin_Enable_ARA
        if (auto* dc = getDocumentController())
            if (auto* d = juce::ARADocumentControllerSpecialisation::getSpecialisedDocumentController<kmcd::Document> (dc))
                return d->timeline();
       #endif
        return {};
    }

    std::atomic<double> playhead { -1.0 };
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
private:
    double sr = 48000;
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
        setSize (560, 230);
        startTimerHz (15);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (cBg);
        auto r = getLocalBounds().reduced (14);
        g.setColour (cText); g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
        g.drawText ("VOCAL PUSH  CHORD DETECTOR", r.removeFromTop (22), juce::Justification::centredLeft);
        g.setColour (cDim); g.setFont (juce::FontOptions (11.0f));
        g.drawText ("KieseMusic", getLocalBounds().reduced (14).removeFromTop (22), juce::Justification::centredRight);
        r.removeFromTop (4);

        // Status
        juce::String status; juce::Colour sc = cDim;
        if (! proc.bound()) { status = juce::String::fromUTF8 ("Nicht über ARA geladen – in Reaper als ARA-Effekt auf die Akkord-Spur legen (FX-Liste: \"ARA\")."); sc = cOrange; }
        else if (tl.state == 0) status = juce::String::fromUTF8 ("Warte auf Audio der Akkord-Spur …");
        else if (tl.state == 1) { status = juce::String::fromUTF8 ("Analysiere Akkorde … ") + juce::String (juce::roundToInt (tl.progress * 100.0f)) + " %"; sc = cGold; }
        else { status = juce::String::fromUTF8 ("Bereit ✓  ") + juce::String ((int) tl.segs.size()) + " Abschnitte"
                        + (tl.trackName.isNotEmpty() ? juce::String::fromUTF8 ("  ·  Spur: ") + tl.trackName : juce::String())
                        + juce::String::fromUTF8 ("  ·  wird an Vocal Push weitergegeben (Modus BEAT)"); sc = juce::Colour (0xff7fd18b); }
        g.setColour (sc); g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText (status, r.removeFromTop (30), juce::Justification::centredLeft, 2);

        // aktueller Akkord groß
        auto mid = r.removeFromTop (78);
        g.setColour (cPanel); g.fillRoundedRectangle (mid.toFloat(), 8.0f);
        const int now = ph >= 0 ? tl.at (ph) : -1;
        g.setColour (now >= 0 ? cGold : cDim); g.setFont (juce::FontOptions (44.0f, juce::Font::bold));
        g.drawText (kmchord::chordName (now), mid.removeFromLeft (170), juce::Justification::centred);
        g.setColour (cDim); g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText (juce::String::fromUTF8 ("Aktueller Akkord an der Abspielposition.\nIm großen Plugin unter HARMONY den Modus BEAT wählen."),
                          mid.reduced (10, 6), juce::Justification::centredLeft, 3);
        r.removeFromTop (10);

        // Zeitleiste (ganzer Song)
        auto bar = r.removeFromTop (44).toFloat();
        g.setColour (cPanel); g.fillRoundedRectangle (bar, 6.0f);
        if (! tl.segs.empty())
        {
            const double t0 = tl.segs.front().start, t1 = juce::jmax (t0 + 1.0, tl.segs.back().end);
            auto xOf = [&] (double t) { return bar.getX() + (float) ((t - t0) / (t1 - t0)) * bar.getWidth(); };
            for (auto& s : tl.segs)
            {
                const float x0 = xOf (s.start), x1 = xOf (s.end);
                const bool cur = ph >= s.start && ph < s.end;
                const juce::Colour c = juce::Colour::fromHSV ((float) ((s.chord / 2) % 12) / 12.0f, 0.35f, (s.chord & 1) ? 0.55f : 0.75f, 1.0f);
                g.setColour (c.withAlpha (cur ? 1.0f : 0.7f)); g.fillRect (juce::Rectangle<float> (x0 + 0.5f, bar.getY() + 4, juce::jmax (1.0f, x1 - x0 - 1.0f), bar.getHeight() - 8));
                if (x1 - x0 > 22.0f) { g.setColour (juce::Colours::black.withAlpha (0.8f)); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                                       g.drawText (kmchord::chordName (s.chord), juce::Rectangle<float> (x0, bar.getY(), x1 - x0, bar.getHeight()), juce::Justification::centred); }
            }
            if (ph >= t0 && ph <= t1) { g.setColour (juce::Colours::white); g.fillRect (xOf (ph) - 1.0f, bar.getY(), 2.0f, bar.getHeight()); }
        }
        else { g.setColour (cDim); g.setFont (juce::FontOptions (11.0f)); g.drawText ("(noch keine Akkorde)", bar, juce::Justification::centred); }
    }

private:
    void timerCallback() override
    {
        tl = proc.timeline();
        ph = proc.playhead.load();
        repaint();
    }
    CDProcessor& proc;
    kmchord::Timeline tl;
    double ph = -1;
};

juce::AudioProcessorEditor* CDProcessor::createEditor() { return new CDEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CDProcessor(); }
