#pragma once
#include <JuceHeader.h>
#include "dsp/KMVocalChain.h"

// Parameter-IDs
namespace pid
{
    inline const juce::String push = "push", gain = "gain", tone = "tone", body = "body", mix = "mix",
        rider = "rider", limiter = "limiter", deess = "deess", deharsh = "deharsh",
        satType = "satType", satAmt = "satAmt", lofiType = "lofiType", lofiAmt = "lofiAmt", width = "width",
        dlyOn = "dlyOn", dlyType = "dlyType", dlyDiv = "dlyDiv", dlyFb = "dlyFb", dlyMix = "dlyMix", dlyDuck = "dlyDuck",
        revOn = "revOn", revType = "revType", revSize = "revSize", revMix = "revMix", revDuck = "revDuck";
}

namespace choices
{
    inline const juce::StringArray sat   { "TAPE", "TUBE", "CONSOLE", "CRUNCH", "FUZZ" };
    inline const juce::StringArray lofi  { "OFF", "PHONE", "RADIO", "MEGAPHONE", "VINTAGE", "BITCRUSH", "DESTROY" };
    inline const juce::StringArray dly   { "STEREO", "PING-PONG", "WIDE", "DUB", "TAPE", "SLAPBACK" };
    inline const juce::StringArray div   { "1/1", "1/2", "1/2 D", "1/4", "1/4 D", "1/4 T", "1/8", "1/8 D", "1/8 T", "1/16" };
    inline const juce::StringArray rev   { "ROOM", "PLATE", "HALL", "CHAMBER", "CATHEDRAL" };
}

// Messwerte für die GUI (lock-frei)
struct MeterBus
{
    std::atomic<float> grDown { 0 }, up { 0 }, rider { 0 }, deess { 0 }, limit { 0 }, sat { 0 }, lofi { 0 },
                       dly { 0 }, dlyDuck { 0 }, rev { 0 }, revDuck { 0 }, inPeak { 0 }, outPeak { 0 }, bpm { 120 };
    std::array<std::atomic<float>, km::DeHarsh::kBands> harsh {};
};

class KMVocalPushProcessor : public juce::AudioProcessor
{
public:
    KMVocalPushProcessor();
    ~KMVocalPushProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    struct Preset
    {
        juce::String name, category;
        std::vector<std::pair<juce::String, float>> values;   // nicht genannte Parameter = Standardwert
    };
    static const std::vector<Preset>& factoryPresets();

    static juce::File userPresetFolder();
    bool saveUserPreset (const juce::File& file);
    bool loadUserPreset (const juce::File& file);

    juce::AudioProcessorValueTreeState apvts;
    MeterBus meters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float get (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }

    km::VocalChain chain;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KMVocalPushProcessor)
};
