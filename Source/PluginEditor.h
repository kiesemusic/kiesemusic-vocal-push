#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

//==============================================================================
// KieseMusic-Farben – hier zentral anpassen (z. B. exakte Hex-Werte der Website)
namespace kmTheme
{
    const juce::Colour background   { 0xff0d0d0f };  // fast schwarz
    const juce::Colour panel        { 0xff17171b };
    const juce::Colour panelEdge    { 0xff2a2a31 };
    const juce::Colour accent       { 0xfff2b632 };  // KieseMusic-Akzent (Gold) – anpassen
    const juce::Colour accentHot    { 0xffff5a1f };  // für starke Gain Reduction
    const juce::Colour text         { 0xfff4f4f4 };
    const juce::Colour textDim      { 0xff8d8d96 };
}

//==============================================================================
class KMLookAndFeel : public juce::LookAndFeel_V4
{
public:
    KMLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
};

//==============================================================================
class GainReductionMeter : public juce::Component
{
public:
    void setValues (float grDb, float outDb);
    void paint (juce::Graphics&) override;
private:
    float gr = 0.0f, grHold = 0.0f, out = -100.0f;
};

//==============================================================================
class KMVocalPushEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KMVocalPushEditor (KMVocalPushProcessor&);
    ~KMVocalPushEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshPresetList();
    void presetChosen();
    void stepPreset (int delta);
    void savePreset();

    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    void setupKnob (Knob&, const juce::String& paramId, const juce::String& name);

    KMVocalPushProcessor& proc;
    KMLookAndFeel lnf;

    Knob push, gain, body, mix;
    juce::ToggleButton lofiButton { "LOFI" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lofiAttachment;

    juce::ComboBox presetBox;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, saveButton { "SAVE" };
    juce::Array<juce::File> userPresetFiles;
    std::unique_ptr<juce::FileChooser> chooser;

    GainReductionMeter meter;
    juce::Image logo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KMVocalPushEditor)
};
