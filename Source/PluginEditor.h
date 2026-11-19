#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "KMGui.h"

//==============================================================================
// Seiten
struct MainPage : public juce::Component
{
    MainPage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

    KMVocalPushProcessor& proc;
    kmui::Knob push, gain, tone, body, mix;
    kmui::Toggle rider, limiter;
    juce::Label toneName;
};

struct CleanPage : public juce::Component
{
    CleanPage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

    KMVocalPushProcessor& proc;
    kmui::Knob deess, deharsh;
    kmui::MiniBar deessBar { "WORK", 18.0f };
    kmui::HarshDisplay harsh;
};

struct ColorPage : public juce::Component
{
    ColorPage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

    KMVocalPushProcessor& proc;
    kmui::Segments satType;
    kmui::Knob satAmt;
    kmui::MiniBar satBar { "DRIVE", 0.15f };
    kmui::Segments lofiType;
    kmui::Knob lofiAmt;
    kmui::MiniBar lofiBar { "LEVEL", 0.25f };
    kmui::Knob width;
};

struct SpacePage : public juce::Component
{
    SpacePage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

    KMVocalPushProcessor& proc;
    kmui::Toggle dlyOn;   kmui::Choice dlyType, dlyDiv;  kmui::Knob dlyFb, dlyMix, dlyDuck;  kmui::DelayDisplay dlyView;
    kmui::Toggle revOn;   kmui::Choice revType;          kmui::Knob revSize, revMix, revDuck; kmui::ReverbDisplay revView;
    juce::Label bpmLabel;
};

//==============================================================================
class TabBar : public juce::Component
{
public:
    std::function<void (int)> onChange;
    juce::StringArray names { "MAIN", "CLEAN-UP", "COLOR", "SPACE" };
    std::array<bool, 4> active {};
    int current = 0;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
};

//==============================================================================
class KMVocalPushEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KMVocalPushEditor (KMVocalPushProcessor&);
    ~KMVocalPushEditor() override;

    void paint (juce::Graphics&) override {}
    void resized() override;

    static constexpr int W = 960, H = 600;

private:
    struct Content : public juce::Component
    {
        Content (KMVocalPushProcessor&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void tick();
        void showPage (int);

        void refreshPresets();
        void presetChosen();
        void stepPreset (int);
        void savePreset();

        KMVocalPushProcessor& proc;
        juce::Image logo;
        TabBar tabs;
        MainPage main; CleanPage clean; ColorPage color; SpacePage space;
        kmui::GainReductionMeter gr;
        kmui::LevelMeter inMeter { "IN" }, outMeter { "OUT" };
        juce::ComboBox presetBox;
        juce::TextButton prev { "<" }, next { ">" }, save { "SAVE" };
        juce::Array<juce::File> userFiles;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::TooltipWindow tooltips { this, 700 };
    };

    void timerCallback() override;

    kmui::LookAndFeel lnf;
    Content content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KMVocalPushEditor)
};
