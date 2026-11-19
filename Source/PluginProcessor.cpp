#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace ids
{
    static const juce::String push = "push", gain = "gain", body = "body", mix = "mix", lofi = "lofi";
}

//==============================================================================
KMVocalPushProcessor::KMVocalPushProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "KMVocalPush", createLayout())
{
    pPush = apvts.getRawParameterValue (ids::push);
    pGain = apvts.getRawParameterValue (ids::gain);
    pBody = apvts.getRawParameterValue (ids::body);
    pMix  = apvts.getRawParameterValue (ids::mix);
    pLofi = apvts.getRawParameterValue (ids::lofi);
}

juce::AudioProcessorValueTreeState::ParameterLayout KMVocalPushProcessor::createLayout()
{
    using namespace juce;
    auto pct = [] (float v, int) { return String (juce::roundToInt (v)) + " %"; };
    auto db  = [] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; };

    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::push, 1 }, "Push",
                    NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::gain, 1 }, "Gain",
                    NormalisableRange<float> (-12.0f, 24.0f, 0.1f), 0.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction (db)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::body, 1 }, "Body",
                    NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mix, 1 }, "Mix",
                    NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::lofi, 1 }, "Lofi", false));
    return layout;
}

//==============================================================================
bool KMVocalPushProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void KMVocalPushProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const auto numCh = (size_t) juce::jmax (1, getTotalNumOutputChannels());

    // 2x-Oversampling (linearphasig) gegen Aliasing durch Sättigung und schnelles Attack
    oversampler = std::make_unique<juce::dsp::Oversampling<float>> (
        numCh, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    oversampler->initProcessing ((size_t) samplesPerBlock);
    setLatencySamples (juce::roundToInt (oversampler->getLatencyInSamples()));

    comp.prepare (sampleRate * 2.0);
}

void KMVocalPushProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    km::VocalCompressor::Params p;
    p.push   = pPush->load() / 100.0f;
    p.gainDb = pGain->load();
    p.body   = pBody->load() / 100.0f;
    p.mix    = pMix->load() / 100.0f;
    p.lofi   = pLofi->load() > 0.5f;
    comp.setParams (p);

    juce::dsp::AudioBlock<float> block (buffer);
    auto up = oversampler->processSamplesUp (block);

    const int numCh = (int) up.getNumChannels();
    float* chans[2] = { up.getChannelPointer (0), numCh > 1 ? up.getChannelPointer (1) : nullptr };
    comp.process (chans, juce::jmin (numCh, 2), (int) up.getNumSamples());

    oversampler->processSamplesDown (block);

    grMeterDb.store (comp.getGainReductionDb());
    float peak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        peak = juce::jmax (peak, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
    outMeterDb.store (juce::Decibels::gainToDecibels (peak, -100.0f));
}

//==============================================================================
const std::vector<KMVocalPushProcessor::Preset>& KMVocalPushProcessor::factoryPresets()
{
    //                    Name                     Push  Gain  Body  Mix   Lofi
    static const std::vector<Preset> presets {
        { "Default",                               50.f,  0.f,  0.f, 100.f, false },
        { "Clean Lead",                            35.f,  3.f, 10.f, 100.f, false },
        { "Modern Rock Lead",                      65.f,  6.f, 20.f, 100.f, false },
        { "Metal Scream – Slam It",                90.f, 10.f, 30.f, 100.f, false },
        { "Parallel Glue",                         80.f,  4.f, 15.f,  45.f, false },
        { "Backing Vocals – Tucked",               70.f,  2.f,  0.f, 100.f, false },
        { "Rap / Spoken – Upfront",                60.f,  5.f, 35.f, 100.f, false },
        { "Telephone Bridge",                      75.f,  8.f,  0.f, 100.f, true  },
        { "Lofi Parallel Grit",                    95.f, 12.f,  0.f,  30.f, true  },
        { "Drum Room Smash",                      100.f, 14.f, 40.f,  35.f, false },
    };
    return presets;
}

int KMVocalPushProcessor::getNumPrograms() { return (int) factoryPresets().size(); }

const juce::String KMVocalPushProcessor::getProgramName (int index)
{
    if (juce::isPositiveAndBelow (index, getNumPrograms()))
        return juce::String::fromUTF8 (factoryPresets()[(size_t) index].name);
    return {};
}

void KMVocalPushProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;
    currentProgram = index;
    const auto& pr = factoryPresets()[(size_t) index];

    auto set = [this] (const juce::String& id, float value)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    set (ids::push, pr.push); set (ids::gain, pr.gain); set (ids::body, pr.body);
    set (ids::mix, pr.mix);   set (ids::lofi, pr.lofi ? 1.0f : 0.0f);
}

//==============================================================================
juce::File KMVocalPushProcessor::userPresetFolder()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                   .getChildFile ("KieseMusic").getChildFile ("Vocal Push Presets");
    dir.createDirectory();
    return dir;
}

bool KMVocalPushProcessor::saveUserPreset (const juce::File& file)
{
    if (auto xml = apvts.copyState().createXml())
        return xml->writeTo (file);
    return false;
}

bool KMVocalPushProcessor::loadUserPreset (const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse (file))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            return true;
        }
    return false;
}

void KMVocalPushProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void KMVocalPushProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessorEditor* KMVocalPushProcessor::createEditor()
{
    return new KMVocalPushEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KMVocalPushProcessor();
}
