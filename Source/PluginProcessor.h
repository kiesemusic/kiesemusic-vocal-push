#pragma once
#include <JuceHeader.h>
#include "KMVocalCompressor.h"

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
    double getTailLengthSeconds() const override { return 0.0; }

    // Factory-Presets als Programme (Host-Presetliste)
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    struct Preset { const char* name; float push, gain, body, mix; bool lofi; };
    static const std::vector<Preset>& factoryPresets();

    // Nutzer-Presets (*.kmpreset im Ordner Dokumente/KieseMusic/Vocal Push Presets)
    static juce::File userPresetFolder();
    bool saveUserPreset (const juce::File& file);
    bool loadUserPreset (const juce::File& file);

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> grMeterDb { 0.0f };
    std::atomic<float> outMeterDb { -100.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    km::VocalCompressor comp;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    int currentProgram = 0;

    std::atomic<float>* pPush = nullptr;
    std::atomic<float>* pGain = nullptr;
    std::atomic<float>* pBody = nullptr;
    std::atomic<float>* pMix  = nullptr;
    std::atomic<float>* pLofi = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KMVocalPushProcessor)
};
