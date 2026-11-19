#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "KMGui.h"

//==============================================================================
// Großes GR-Meter (Downward nach unten, Upward nach oben) + IN/OUT
class MainMeters : public juce::Component
{
public:
    void setValues (float downDb, float upDb, float limitDb, float inPk, float outPk);
    void paint (juce::Graphics&) override;
private:
    float down = 0, up = 0, hold = 0, lim = 0, in = -60, out = -60;
};

//==============================================================================
// Seite 1: komplette Kette in Signalfluss-Reihenfolge
class ChainPage : public juce::Component
{
public:
    explicit ChainPage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (float phase);

private:
    KMVocalPushProcessor& proc;

    // CLEAN UP
    kmui::PowerButton cleanPower;
    kmui::VisualScreen riderScreen { "INPUT RIDER" }, deessScreen { "DE-ESSER" }, harshScreen { "DE-HARSH  1k - 15k" }, dereverbScreen { "DE-REVERB" };
    kmui::Fader lift, tame;
    kmui::Knob deess, deharsh, dereverb;
    // MAIN
    kmui::Knob push, gain, tone, body, mix;
    kmui::Toggle limiter;
    MainMeters meters;
    // COLOR
    kmui::PowerButton colorPower;
    kmui::CarouselScreen satScreen, lofiScreen;
    kmui::Knob satAmt, lofiAmt, width;
    // SPACE
    kmui::PowerButton spacePower;
    kmui::Toggle dlyOn, revOn;
    kmui::CarouselScreen dlyScreen, revScreen;
    kmui::Choice dlyDiv;
    kmui::Knob dlyFb, dlyMix, dlyDuck, dlyWidth, revSize, revMix, revDuck;
    kmui::VisualScreen dlyDuckScreen { "DUCKING" }, revDuckScreen { "DUCKING" };

    std::array<float, 140> riderHist {};
    int riderPos = 0;
    std::array<float, km::DeHarsh::kBands> harsh {};
    float deessV = 0, dereverbV = 0, satV = 0, lofiV = 0, dlyV = 0, dlyDuckV = 0, revV = 0, revDuckV = 0, ph = 0;

    juce::Rectangle<int> cardDyn, cardRes, cardMain, cardColor, cardDly, cardRev;
    void dim (std::initializer_list<juce::Component*>, bool on);
};

//==============================================================================
// Seite 2: CREATIVE
class CreativePage : public juce::Component
{
public:
    explicit CreativePage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (float phase);

private:
    KMVocalPushProcessor& proc;
    struct Card
    {
        juce::String title, text;
        std::unique_ptr<kmui::VisualScreen> screen;
        std::unique_ptr<kmui::Fader> fader;
        juce::Rectangle<int> bounds;
    };
    std::array<Card, 6> cards;
    kmui::Segments revDiv;
    std::array<float, 6> lv {};
    float freezeHold = 0, ph = 0, pitch = 0;
    int latencyMs = 0;
};

//==============================================================================
class ThemeButton : public juce::Button
{
public:
    ThemeButton() : juce::Button ("theme") {}
    void paintButton (juce::Graphics&, bool hi, bool down) override;
};

//==============================================================================
class KMVocalPushEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KMVocalPushEditor (KMVocalPushProcessor&);
    ~KMVocalPushEditor() override;

    void paint (juce::Graphics&) override {}
    void resized() override;

    static constexpr int W = 1400, H = 760;

private:
    struct Content : public juce::Component
    {
        Content (KMVocalPushProcessor&, kmui::LookAndFeel&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void tick();
        void showPage (int);
        void toggleTheme();

        void refreshPresets();
        void presetChosen();
        void stepPreset (int);
        void savePreset();

        KMVocalPushProcessor& proc;
        kmui::LookAndFeel& lnf;
        juce::Image logo;
        ChainPage chain;
        CreativePage creative;
        juce::TextButton pageChain { "VOCAL CHAIN" }, pageCreative { "CREATIVE" };
        ThemeButton themeBtn;
        juce::ComboBox presetBox;
        juce::TextButton prev { "<" }, next { ">" }, save { "SAVE" };
        juce::Array<juce::File> userFiles;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::TooltipWindow tooltips { this, 700 };
        float phase = 0;
    };

    void timerCallback() override;

    kmui::LookAndFeel lnf;
    Content content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KMVocalPushEditor)
};
