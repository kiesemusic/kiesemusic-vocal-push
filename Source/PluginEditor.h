#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "KMGui.h"

//==============================================================================
class MainMeters : public juce::Component
{
public:
    bool setValues (float downDb, float upDb, float limitDb, float inPk, float outPk);   // true = neu zeichnen
    void paint (juce::Graphics&) override;
private:
    float down = 0, up = 0, hold = 0, lim = 0, in = -60, out = -60;
    float pDown = -1, pUp = -1, pIn = -1, pOut = -1, pHold = -1;
};

//==============================================================================
// Seite 1: MAIN | CLEAN UP | COLOR | SPACE
class ChainPage : public juce::Component
{
public:
    explicit ChainPage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (float phase);

private:
    void renderStatic (juce::Graphics&);
    void dim (std::initializer_list<juce::Component*>, bool on);

    KMVocalPushProcessor& proc;
    kmui::BackgroundCache cache;

    // MAIN
    kmui::Knob push, gain, tone, body, mix;
    kmui::Toggle limiter;
    MainMeters meters;
    // CLEAN UP
    kmui::PowerButton cleanPower;
    kmui::VisualScreen riderScreen { "INPUT RIDER" }, deessScreen { "DE-ESSER" }, harshScreen { "DE-HARSH  1k - 15k" }, dereverbScreen { "DE-REVERB" };
    kmui::Fader lift, tame;
    kmui::Knob deess, deharsh, dereverb;
    // COLOR
    kmui::PowerButton satPower, lofiPower, dblPower;
    kmui::VisualScreen satScreen { "" }, lofiScreen { "" };
    kmui::TileSelector satTypes, lofiTypes;
    kmui::Knob satAmt, lofiAmt, width;
    // SPACE
    kmui::PowerButton spacePower;
    kmui::Toggle dlyOn, revOn;
    kmui::VisualScreen dlyScreen { "" }, revScreen { "" };
    kmui::TileSelector dlyTypes, revTypes;
    kmui::Choice dlyDiv;
    kmui::Knob dlyFb, dlyMix, dlyDuck, dlyWidth, revSize, revMix, revDuck;

    std::array<float, 140> riderHist {};
    int riderPos = 0;
    std::array<float, km::DeHarsh::kBands> harsh {};
    float deessV = 0, dereverbV = 0, satV = 0, lofiV = 0, dlyV = 0, dlyDuckV = 0, revV = 0, revDuckV = 0;
    float pRider = 1e9f, pHarsh = 1e9f, pDeess = 1e9f, pDerev = 1e9f, pSat = 1e9f, pLofi = 1e9f, pDly = 1e9f, pRev = 1e9f;

    juce::Rectangle<int> cardMain, cardDyn, cardRes, cardColor, cardDly, cardRev;
    juce::Rectangle<int> boxSat, boxLofi, boxDbl;
};

//==============================================================================
class CreativePage : public juce::Component
{
public:
    explicit CreativePage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (float phase);

private:
    void renderStatic (juce::Graphics&);
    KMVocalPushProcessor& proc;
    kmui::BackgroundCache cache;
    struct Card
    {
        juce::String title, text;
        std::unique_ptr<kmui::VisualScreen> screen;
        std::unique_ptr<kmui::Fader> fader;
        std::unique_ptr<kmui::Toggle> solo;
        juce::Rectangle<int> bounds;
    };
    std::array<Card, km::cfCount> cards;
    kmui::Segments revDiv, revMode, gateDiv;
    std::array<float, km::cfCount> lv {};
    juce::Rectangle<int> monitorBox;
    float pitchV = 0; int latMs = 0;
    float ph = 0;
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
        kmui::BackgroundCache cache;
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
