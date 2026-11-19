#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

//==============================================================================
KMVocalPushProcessor::KMVocalPushProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  AudioChannelSet::stereo(), true)
                        .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "KMVocalPush", createLayout())
{
}

AudioProcessorValueTreeState::ParameterLayout KMVocalPushProcessor::createLayout()
{
    auto pct  = [] (float v, int) { return String (roundToInt (v)) + " %"; };
    auto db   = [] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; };
    auto tone = [] (float v, int)
    {
        if (std::abs (v) < 3.0f) return String ("NEUTRAL");
        static const char* names[] = { "WARM", "SMOOTH", "NEUTRAL", "PRESENCE", "AIR" };
        const int i = jlimit (0, 4, roundToInt ((v + 100.0f) / 50.0f));
        return String (names[i]) + " " + String (roundToInt (std::abs (v)));
    };

    AudioProcessorValueTreeState::ParameterLayout L;
    auto fl = [&] (const String& id, const String& name, float lo, float hi, float def, auto fn)
    {
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 0.1f), def,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (fn)));
    };
    auto bl = [&] (const String& id, const String& name, bool def) { L.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto ch = [&] (const String& id, const String& name, const StringArray& c, int def) { L.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, c, def)); };

    fl (pid::push,    "Push",     0, 100, 50, pct);
    fl (pid::gain,    "Gain",   -12,  24,  0, db);
    fl (pid::tone,    "Tone",  -100, 100,  0, tone);
    fl (pid::body,    "Body",     0, 100,  0, pct);
    fl (pid::mix,     "Mix",      0, 100, 100, pct);
    bl (pid::rider,   "Input Rider", false);
    bl (pid::limiter, "Output Limiter", true);
    fl (pid::deess,   "De-Esser", 0, 100,  0, pct);
    fl (pid::deharsh, "De-Harsh", 0, 100,  0, pct);
    ch (pid::satType, "Saturation Type", choices::sat, 0);
    fl (pid::satAmt,  "Saturation", 0, 100, 0, pct);
    ch (pid::lofiType,"Lofi Type", choices::lofi, 0);
    fl (pid::lofiAmt, "Lofi Amount", 0, 100, 70, pct);
    fl (pid::width,   "Doubler", 0, 100, 0, pct);
    bl (pid::dlyOn,   "Delay On", false);
    ch (pid::dlyType, "Delay Type", choices::dly, 0);
    ch (pid::dlyDiv,  "Delay Time", choices::div, 3);
    fl (pid::dlyFb,   "Delay Feedback", 0, 100, 35, pct);
    fl (pid::dlyMix,  "Delay Mix", 0, 100, 25, pct);
    fl (pid::dlyDuck, "Delay Ducking", 0, 100, 50, pct);
    bl (pid::revOn,   "Reverb On", false);
    ch (pid::revType, "Reverb Type", choices::rev, 1);
    fl (pid::revSize, "Reverb Size", 0, 100, 50, pct);
    fl (pid::revMix,  "Reverb Mix", 0, 100, 20, pct);
    fl (pid::revDuck, "Reverb Ducking", 0, 100, 50, pct);
    return L;
}

//==============================================================================
bool KMVocalPushProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != AudioChannelSet::mono() && out != AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void KMVocalPushProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const auto numCh = (size_t) jmax (1, getTotalNumOutputChannels());
    oversampler = std::make_unique<dsp::Oversampling<float>> (numCh, 1, dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    oversampler->initProcessing ((size_t) samplesPerBlock);

    chain.prepare (sampleRate * 2.0);
    setLatencySamples (roundToInt (oversampler->getLatencyInSamples() + chain.latencySamples() / 2.0));
}

void KMVocalPushProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    double bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm()) bpm = *b;

    km::ChainParams p;
    p.push    = get (pid::push) / 100.0f;
    p.gainDb  = get (pid::gain);
    p.tone    = get (pid::tone) / 100.0f;
    p.body    = get (pid::body) / 100.0f;
    p.mix     = get (pid::mix) / 100.0f;
    p.rider   = get (pid::rider) > 0.5f;
    p.limiter = get (pid::limiter) > 0.5f;
    p.deess   = get (pid::deess) / 100.0f;
    p.deharsh = get (pid::deharsh) / 100.0f;
    p.satType = (int) get (pid::satType);
    p.satAmt  = get (pid::satAmt) / 100.0f;
    p.lofiType = (int) get (pid::lofiType);
    p.lofiAmt = get (pid::lofiAmt) / 100.0f;
    p.width   = get (pid::width) / 100.0f;
    p.dlyOn   = get (pid::dlyOn) > 0.5f;
    p.dlyType = (int) get (pid::dlyType);
    p.dlyDiv  = (int) get (pid::dlyDiv);
    p.dlyFb   = get (pid::dlyFb) / 100.0f;
    p.dlyMix  = get (pid::dlyMix) / 100.0f;
    p.dlyDuck = get (pid::dlyDuck) / 100.0f;
    p.revOn   = get (pid::revOn) > 0.5f;
    p.revType = (int) get (pid::revType);
    p.revSize = get (pid::revSize) / 100.0f;
    p.revMix  = get (pid::revMix) / 100.0f;
    p.revDuck = get (pid::revDuck) / 100.0f;
    p.bpm     = bpm;
    chain.setParams (p);

    dsp::AudioBlock<float> block (buffer);
    auto up = oversampler->processSamplesUp (block);
    const int numCh = (int) up.getNumChannels();
    float* chans[2] = { up.getChannelPointer (0), numCh > 1 ? up.getChannelPointer (1) : nullptr };
    chain.process (chans, jmin (numCh, 2), (int) up.getNumSamples());
    oversampler->processSamplesDown (block);

    const auto& m = chain.getMeters();
    meters.grDown = m.grDownDb; meters.up = m.upDb; meters.rider = m.riderDb; meters.deess = m.deessDb;
    meters.limit = m.limitDb; meters.sat = m.satActivity; meters.lofi = m.lofiLevel;
    meters.dly = m.dlyLevel; meters.dlyDuck = m.dlyDuckDb; meters.rev = m.revLevel; meters.revDuck = m.revDuckDb;
    meters.inPeak = m.inPeak; meters.outPeak = m.outPeak; meters.bpm = (float) bpm;
    for (size_t b = 0; b < m.harshCuts.size(); ++b) meters.harsh[b] = m.harshCuts[b];
}

//==============================================================================
// Factory-Presets – nur abweichende Werte, alles andere = Standard
const std::vector<KMVocalPushProcessor::Preset>& KMVocalPushProcessor::factoryPresets()
{
    using namespace pid;
    static const std::vector<Preset> presets {
        { "Default", "INIT", {} },

        // --- MALE
        { "Male Rock Lead", "MALE",   { { push, 70 }, { gain, 2 }, { tone, 35 }, { body, 25 }, { deess, 35 }, { deharsh, 25 }, { satType, 0 }, { satAmt, 15 },
                                        { revOn, 1 }, { revType, 1 }, { revMix, 12 }, { revDuck, 60 } } },
        { "Male Pop Upfront", "MALE", { { push, 60 }, { tone, 50 }, { body, 15 }, { deess, 40 }, { deharsh, 30 }, { rider, 1 },
                                        { dlyOn, 1 }, { dlyType, 2 }, { dlyDiv, 6 }, { dlyFb, 20 }, { dlyMix, 15 }, { dlyDuck, 70 },
                                        { revOn, 1 }, { revType, 1 }, { revMix, 15 }, { revDuck, 50 } } },
        { "Male Warm Ballad", "MALE", { { push, 45 }, { tone, -40 }, { body, 35 }, { deess, 25 }, { deharsh, 15 }, { satType, 1 }, { satAmt, 10 },
                                        { revOn, 1 }, { revType, 2 }, { revSize, 60 }, { revMix, 22 }, { revDuck, 40 } } },

        // --- FEMALE
        { "Female Pop Air", "FEMALE", { { push, 60 }, { tone, 80 }, { body, 5 }, { deess, 55 }, { deharsh, 45 }, { rider, 1 }, { width, 15 },
                                        { dlyOn, 1 }, { dlyType, 1 }, { dlyDiv, 6 }, { dlyFb, 25 }, { dlyMix, 14 }, { dlyDuck, 70 },
                                        { revOn, 1 }, { revType, 1 }, { revMix, 18 }, { revDuck, 55 } } },
        { "Female Rock Belt", "FEMALE", { { push, 75 }, { gain, 2 }, { tone, 30 }, { body, 10 }, { deess, 50 }, { deharsh, 55 }, { satType, 0 }, { satAmt, 12 },
                                          { revOn, 1 }, { revType, 3 }, { revMix, 12 }, { revDuck, 60 } } },
        { "Female Soft Intimate", "FEMALE", { { push, 40 }, { tone, -25 }, { body, 15 }, { deess, 45 }, { deharsh, 35 }, { mix, 70 },
                                              { revOn, 1 }, { revType, 0 }, { revSize, 40 }, { revMix, 15 }, { revDuck, 30 } } },

        // --- METAL / HEAVY
        { "Metal Scream - Slam It", "METAL", { { push, 100 }, { gain, 3 }, { tone, 20 }, { body, 35 }, { deharsh, 60 }, { deess, 20 }, { satType, 3 }, { satAmt, 25 },
                                               { revOn, 1 }, { revType, 2 }, { revMix, 10 }, { revDuck, 80 } } },
        { "Metal Clean Chorus", "METAL", { { push, 85 }, { gain, 2 }, { tone, 55 }, { body, 20 }, { deess, 45 }, { deharsh, 50 }, { width, 35 },
                                           { dlyOn, 1 }, { dlyType, 2 }, { dlyDiv, 3 }, { dlyFb, 25 }, { dlyMix, 12 }, { dlyDuck, 80 },
                                           { revOn, 1 }, { revType, 2 }, { revSize, 65 }, { revMix, 18 }, { revDuck, 70 } } },
        { "Core Gang Shouts", "METAL", { { push, 95 }, { tone, 10 }, { body, 30 }, { satType, 3 }, { satAmt, 35 }, { width, 70 }, { deharsh, 40 },
                                         { revOn, 1 }, { revType, 3 }, { revMix, 20 }, { revDuck, 30 } } },
        { "Distorted Grit Layer", "METAL", { { push, 90 }, { satType, 4 }, { satAmt, 45 }, { tone, 25 }, { mix, 50 }, { deharsh, 50 } } },

        // --- RAP / URBAN
        { "Rap Upfront Dry", "RAP", { { push, 80 }, { gain, 2 }, { tone, 40 }, { body, 40 }, { deess, 45 }, { deharsh, 30 }, { rider, 1 } } },
        { "Trap Adlibs", "RAP",     { { push, 85 }, { tone, 60 }, { width, 50 }, { lofiType, 2 }, { lofiAmt, 30 },
                                      { dlyOn, 1 }, { dlyType, 1 }, { dlyDiv, 8 }, { dlyFb, 30 }, { dlyMix, 25 }, { dlyDuck, 60 } } },

        // --- FX / CREATIVE
        { "Telephone Bridge", "FX",     { { push, 75 }, { lofiType, 1 }, { lofiAmt, 70 }, { revOn, 1 }, { revType, 0 }, { revMix, 10 } } },
        { "Megaphone Shout", "FX",      { { push, 90 }, { lofiType, 3 }, { lofiAmt, 80 }, { dlyOn, 1 }, { dlyType, 5 }, { dlyFb, 20 }, { dlyMix, 20 } } },
        { "Old Radio Intro", "FX",      { { push, 70 }, { lofiType, 2 }, { lofiAmt, 60 }, { revOn, 1 }, { revType, 0 }, { revSize, 30 }, { revMix, 12 } } },
        { "Vintage Tape Dream", "FX",   { { push, 55 }, { tone, -30 }, { lofiType, 4 }, { lofiAmt, 60 }, { satType, 0 }, { satAmt, 20 },
                                          { dlyOn, 1 }, { dlyType, 4 }, { dlyDiv, 4 }, { dlyFb, 45 }, { dlyMix, 25 }, { dlyDuck, 50 },
                                          { revOn, 1 }, { revType, 2 }, { revMix, 20 } } },
        { "Bitcrushed Hook", "FX",      { { push, 80 }, { lofiType, 5 }, { lofiAmt, 55 }, { mix, 80 } } },
        { "Destroyed Walkie", "FX",     { { push, 95 }, { lofiType, 6 }, { lofiAmt, 75 } } },
        { "Dub Delay Throw", "FX",      { { push, 65 }, { dlyOn, 1 }, { dlyType, 3 }, { dlyDiv, 4 }, { dlyFb, 70 }, { dlyMix, 35 }, { dlyDuck, 85 },
                                          { revOn, 1 }, { revType, 1 }, { revMix, 12 } } },
        { "Huge Cathedral", "FX",       { { push, 60 }, { tone, 40 }, { revOn, 1 }, { revType, 4 }, { revSize, 70 }, { revMix, 35 }, { revDuck, 75 } } },

        // --- PARALLEL / UTILITY
        { "Parallel Glue", "UTILITY",       { { push, 85 }, { mix, 40 }, { gain, 3 } } },
        { "Backing Vocals Tucked", "UTILITY", { { push, 75 }, { tone, -20 }, { deess, 60 }, { deharsh, 40 }, { width, 40 }, { body, 0 } } },
        { "Podcast / Voiceover", "UTILITY", { { push, 65 }, { tone, 15 }, { body, 30 }, { deess, 40 }, { deharsh, 30 }, { rider, 1 } } },
    };
    return presets;
}

int KMVocalPushProcessor::getNumPrograms() { return (int) factoryPresets().size(); }

const String KMVocalPushProcessor::getProgramName (int index)
{
    return isPositiveAndBelow (index, getNumPrograms()) ? factoryPresets()[(size_t) index].name : String();
}

void KMVocalPushProcessor::setCurrentProgram (int index)
{
    if (! isPositiveAndBelow (index, getNumPrograms())) return;
    currentProgram = index;
    const auto& pr = factoryPresets()[(size_t) index];

    for (auto* param : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (param))
            rp->setValueNotifyingHost (rp->getDefaultValue());

    for (const auto& [id, value] : pr.values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

//==============================================================================
File KMVocalPushProcessor::userPresetFolder()
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("KieseMusic").getChildFile ("Vocal Push Presets");
    dir.createDirectory();
    return dir;
}

bool KMVocalPushProcessor::saveUserPreset (const File& file)
{
    if (auto xml = apvts.copyState().createXml()) return xml->writeTo (file);
    return false;
}

bool KMVocalPushProcessor::loadUserPreset (const File& file)
{
    if (auto xml = XmlDocument::parse (file))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (ValueTree::fromXml (*xml));
            return true;
        }
    return false;
}

void KMVocalPushProcessor::getStateInformation (MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

void KMVocalPushProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (ValueTree::fromXml (*xml));
}

AudioProcessorEditor* KMVocalPushProcessor::createEditor() { return new KMVocalPushEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KMVocalPushProcessor(); }
