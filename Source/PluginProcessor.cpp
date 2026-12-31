#include <map>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#if KM_HAS_BURPS
 #include "BinaryData.h"
#endif

using namespace juce;

//==============================================================================
static juce::File settingsFile();

KMVocalPushProcessor::KMVocalPushProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  AudioChannelSet::stereo(), true)
                        .withOutput ("Output", AudioChannelSet::stereo(), true)
                        .withInput  ("Sidechain (Beat)", AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "KMVocalPush", createLayout())
{
    for (int i = 0; i < km::eq::kBands; ++i)      // MANUAL EQ: Parameter-Zeiger einmal hier holen (nicht im Audio-Thread)
    {
        const char* k[9] = { "On", "Type", "Freq", "Gain", "Q", "Slope", "DynR", "DynT", "Mode" };
        std::array<std::atomic<float>*, 9> e {};
        for (int j = 0; j < 9; ++j) e[(size_t) j] = apvts.getRawParameterValue (pid::eqB (i, k[j]));
        eqPtrs.push_back (e);
    }
    for (int i = 0; i < 6; ++i) rnPtrs.push_back ({ apvts.getRawParameterValue (pid::eqRn (i, "F")), apvts.getRawParameterValue (pid::eqRn (i, "G")), apvts.getRawParameterValue (pid::eqRn (i, "Q")) });
    apvts.state.setProperty ("darkMode", true, nullptr);
    apvts.state.setProperty ("slotRow", 8, nullptr);   // 8 Stimmen pro Reihe (für Projekt-Übernahme älterer Versionen)
    apvts.state.setProperty ("compOrder", 2, nullptr); // Kompressor-Reihenfolge VELVET, PUSH, OPTO
    apvts.state.setProperty ("revTypeOrder", 2, nullptr); // Hall-Typen CATHEDRAL, VELVET PLATE, PAD
   #if KM_HAS_BURPS
    burpBank.parse (BinaryData::burps_bin, (size_t) BinaryData::burps_binSize);
   #endif
   #if KM_HAS_PREVIEW
    {   // Vorhör-Töne: "KMPV", Anzahl, je (Grundton, Länge, int16 @ 48 kHz)
        MemoryInputStream in (BinaryData::preview_bin, (size_t) BinaryData::preview_binSize, false);
        char magic[4] = {}; in.read (magic, 4);
        if (std::memcmp (magic, "KMPV", 4) == 0)
        {
            const int cnt = in.readInt();
            for (int i = 0; i < cnt && ! in.isExhausted(); ++i)
            {
                PreviewSample ps; ps.root = in.readInt(); const int len = in.readInt();
                ps.data.resize ((size_t) jmax (0, len));
                for (auto& v : ps.data) v = (float) in.readShort() / 32768.0f;
                previewBank.push_back (std::move (ps));
            }
        }
    }
   #endif
    harmony.loadContent = [this]() -> std::shared_ptr<km::ContentModel>
    {
        File cf; { const ScopedLock sl (harmonyLock); cf = contentFile; }
        if (! cf.existsAsFile()) { const ScopedLock sl (harmonyLock); harmonyErr = kmlang::tr ("contentvec.onnx not found", "contentvec.onnx nicht gefunden"); return nullptr; }
        String err; auto m = kmort::cachedContent (cf, err);
        if (! m) { const ScopedLock sl (harmonyLock); harmonyErr = err.isNotEmpty() ? err : String ("contentvec.onnx fehlt"); }
        else { const ScopedLock sl (harmonyLock); harmonyErr.clear(); }
        harmonyLog (m ? "contentvec geladen: " + cf.getFullPathName() : "FEHLER contentvec: " + err);
        return m;
    };
    harmony.loadVoice = [this] (int slot) -> std::shared_ptr<km::VoiceModel>
    {
        File vf; String name;
        { const ScopedLock sl (harmonyLock); name = slot < slotNames.size() ? slotNames[slot] : String(); vf = slot < (int) slotFiles.size() ? slotFiles[(size_t) slot] : File(); }
        if (name.isEmpty() || ! vf.existsAsFile()) return nullptr;
        String err; auto m = kmort::cachedVoice (vf, err);
        if (! m) { const ScopedLock sl (harmonyLock); harmonyErr = name + ": " + err; }
        harmonyLog (m ? "Stimme geladen: " + vf.getFullPathName() + " (rechnet mit: " + kmort::backendInfo() + ")" : "FEHLER " + name + ": " + err);
        return m;
    };
    kmort::setPreferGpu (false);   // Harmony Engine rechnet immer auf der CPU (Grafikkarte lieferte auf manchen Rechnern Stille)
    if (auto xml = parseXML (settingsFile())) kmort::setCpuPower (xml->getIntAttribute ("harmonySpeed", 1));
    rescanHarmony();
    kmara::log (String ("Instanz ") + String::toHexString ((pointer_sized_int) this) + String (" gestartet in ") + PluginHostType().getHostDescription() + " · Format " + getWrapperTypeDescription (wrapperType)
                + " · ARA eingebaut: " + (kmara::compiledWithAra() ? "ja" : "nein") + " · ARA-Anfragen bisher: " + String (kmara::diag().factory.load()));
    for (int i = 0; i < km::harmony::kSlots; ++i) { araHum[(size_t) i].reset (9001u + (uint32_t) i); araXf[(size_t) i] = 1.0f; araNoteNow[(size_t) i] = -1; }
    araTimer = std::make_unique<AraTimer> (*this);
    araTimer->startTimerHz (5);
}

AudioProcessorValueTreeState::ParameterLayout KMVocalPushProcessor::createLayout()
{
    auto pct  = [] (float v, int) { return String (roundToInt (v)) + " %"; };
    auto bip  = [] (float v, int) { return (v > 0.5f ? "+" : "") + String (roundToInt (v)); };
    auto db   = [] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; };
    auto tone = [] (float v, int)
    {
        if (std::abs (v) < 3.0f) return String ("NEUTRAL");
        static const char* names[] = { "WARM", "SMOOTH", "NEUTRAL", "PRESENCE", "AIR" };
        return String (names[jlimit (0, 4, roundToInt ((v + 100.0f) / 50.0f))]) + " " + String (roundToInt (std::abs (v)));
    };
    auto body = [] (float v, int)
    {
        if (std::abs (v) < 1.0f) return String ("NEUTRAL");
        return (v > 0 ? String ("FULL +") : String ("CLEAN -")) + String (roundToInt (std::abs (v)));
    };

    AudioProcessorValueTreeState::ParameterLayout L;
    auto fl = [&] (const String& id, const String& name, float lo, float hi, float def, auto fn)
    {
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 0.1f), def,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (fn)));
    };
    auto bl = [&] (const String& id, const String& name, bool def) { L.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto ch = [&] (const String& id, const String& name, const StringArray& c, int def) { L.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, c, def)); };

    // HARMONY ENGINE
    bl (pid::harmonyOn, "Harmony On", false);
    bl (pid::hfxOn, "Harmonic FX On", false);         // beim Öffnen: nur VOCAL CHAIN an
    bl (pid::hxMuteLead, "Harmonic FX Mute Lead", false);   // nur den Effekt hören   // HARMONIE-FX komplett an/aus (aus = normales Echo/Hall der Kette wieder aktiv)   // startet aus: Plugin lädt schneller, KI-Stimmen erst bei Bedarf
    bl (pid::hLeadMute, "Lead Mute", false);
    ch (pid::hMode, "Harmony Mode", choices::hModes, 1);   // Standard: CHORD DETECTOR
    ch (pid::hKeyNote, "Harmony Key Note", choices::hKeyNotes, 2);
    ch (pid::hKeyAcc, "Harmony Key Accidental", choices::hKeyAccs, 0);
    bl (pid::hKeyMinor, "Harmony Key Minor", false);
    fl (pid::hMaster, "Harmony Level", 0, 100, 80, pct);
    fl (pid::hFeeling, "Harmony Feeling", 0, 100, 100, pct);
    fl (pid::hHumanize, "Harmony Humanize", 0, 100, 30, pct);
    fl (pid::hReverbPlus, "Harmony Reverb+", 0, 100, 0, pct);
    fl (pid::hComp, "Harmony Compression", 0, 100, 30, pct);
    for (int i = 0; i < km::harmony::kVisible; ++i)
    {
        const String n = "Voice " + String (i + 1) + " ";
        bl (pid::hOn (i), n + "On", false);
        fl (pid::hLvl (i), n + "Level", 0, 100, 75, pct);
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::hPan (i), 1 }, n + "Pan", NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return std::abs (v) < 0.5f ? String ("C") : (v < 0 ? "L" + String (roundToInt (-v)) : "R" + String (roundToInt (v))); })));
        ch (pid::hOct (i), n + "Octave", choices::hOctave, 1);
        ch (pid::hInt (i), n + "Interval", choices::hInterval, 1);
        ch (pid::hMidi (i), n + "MIDI Note", choices::hMidiNote, 0);
        bl (pid::hSolo (i), n + "Solo", false);
        L.add (std::make_unique<AudioParameterInt> (ParameterID { pid::hMask (i), 1 }, n + "Notes", 0, 4095, scaleMask (0, false)));
    }
    // Verstecktes Gadget: NICHT DRÜCKEN
    bl (pid::burpOn, "Don't Push", false);
    fl (pid::burpAmt, "Don't Push Intensity", 0, 100, 0, pct);
    // Modul-Bypass (Header)
    bl (pid::chainOn, "Vocal Chain On", true);
    bl (pid::creativeOn, "Creative On", false);         // beim Öffnen erst mal aus
    // MAIN
    fl (pid::push,    "Push",     0, 100, 50, pct);
    ch (pid::compType, "Compressor Type", choices::compTypes, 0);
    fl (pid::gain,    "Gain",   -12,  24,  0, db);
    fl (pid::tone,    "Tone",  -100, 100,  0, tone);
    fl (pid::body,    "Body",  -100, 100,  0, body);
    fl (pid::mix,     "Mix",      0, 100, 100, pct);
    bl (pid::limiter, "Output Limiter", true);
    fl (pid::output,  "Output", -24, 6, 0, db);
    // CLEAN UP
    bl (pid::mainOn, "Main On", true);
    bl (pid::bodyX, "Body Plus", false);              // "+": LOW END+ – BODY reicht bis 200 % (dünne Stimmen: mehr Tiefe und Volumen)
    bl (pid::pushX, "Push Extreme", false);           // "+": PUSH reicht von 100 bis 200 %                 // aus = keine Kompression aus dem Plugin
    bl (pid::cleanOn, "Clean Up On", true);
    fl (pid::lift,    "Lift Quiet Syllables", 0, 100, 0, pct);
    fl (pid::tame,    "Tame Loud Syllables",  0, 100, 0, pct);
    fl (pid::deess,   "De-Esser", 0, 100, 0, pct);
    fl (pid::deharsh, "De-Harsh", 0, 100, 0, pct);
    fl (pid::dereverb,"De-Reverb", 0, 100, 0, pct);
    fl (pid::depop,   "De-Pop (Plosives & Clicks)", 0, 100, 0, pct);
    fl (pid::denoise, "Denoiser", 0, 100, 0, pct);
    bl (pid::dDeess, "Delta De-Esser", false); bl (pid::dBreath, "Delta Breath", false); bl (pid::dDereverb, "Delta De-Reverb", false);
    bl (pid::dDepop, "Delta De-Pop", false); bl (pid::dDenoise, "Delta Denoiser", false);
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::breath, 1 }, "Breath", NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f,
                                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return std::abs (v) < 0.5f ? String ("0") : (v < 0 ? String::fromUTF8 ("LEISER ") : String ("LAUTER ")) + String (roundToInt (std::abs (v))); })));
    auto hz = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 1) + " kHz" : String (roundToInt (v)) + " Hz"; };
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::harshLo, 1 }, "De-Harsh Low Limit",
                                                  NormalisableRange<float> (1000.0f, 15000.0f, 1.0f, 0.3f), 1000.0f, AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::harshHi, 1 }, "De-Harsh High Limit",
                                                  NormalisableRange<float> (1000.0f, 15000.0f, 1.0f, 0.3f), 15000.0f, AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
    // COLOR
    bl (pid::colorOn, "Color On", true);
    ch (pid::satType, "Saturation Type", choices::sat, 0);
    fl (pid::satAmt,  "Saturation", 0, 100, 0, pct);
    bl (pid::satOn,   "Saturation On", true);
    bl (pid::lofiOn,  "Lofi On", false);
    bl (pid::dblOn,   "Doubler On", true);
    ch (pid::lofiType,"Lofi Type", choices::lofi, 0);
    fl (pid::lofiAmt, "Lofi Amount", 0, 100, 70, pct);
    fl (pid::width,   "Doubler", 0, 100, 0, pct);
    // SPACE
    bl (pid::spaceOn, "Space On", true);
    bl (pid::dlyOn,   "Delay On", false);
    ch (pid::dlyType, "Delay Type", choices::dly, 0);
    ch (pid::dlyDiv,  "Delay Time", choices::div, 3);
    fl (pid::dlyFb,   "Delay Feedback", 0, 100, 35, pct);
    fl (pid::dlyMix,  "Delay Mix", 0, 100, 25, pct);
    fl (pid::dlyDuck, "Delay Ducking", 0, 100, 50, pct);
    fl (pid::dlyWidth,"Delay Width", 0, 100, 50, pct);
    bl (pid::revOn,   "Reverb On", false);
    ch (pid::revType, "Reverb Type", choices::rev, 0);
    fl (pid::revSize, "Reverb Size", 0, 100, 68, pct);
    fl (pid::revMix,  "Reverb Mix", 0, 100, 53, pct);
    fl (pid::revDuck, "Reverb Ducking", 0, 100, 50, pct);
    fl (pid::hDoubler, "Harmony Doubler", 0, 100, 0, pct);
    {   // HARMONIC FX
        bl (pid::hxDlyExt, "ARA Extended Delay", false);
        auto hfreq = [&] (const String& id, const char* name, float lo, float hi, float def)
        { L.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 1.0f, 0.25f), def,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 1) + " kHz" : String (roundToInt (v)) + " Hz"; }))); };
        hfreq (pid::hxDlyHp, "Harmonic Delay Low Cut", 20.0f, 2000.0f, 220.0f);
        hfreq (pid::hxDlyLp, "Harmonic Delay High Cut", 1500.0f, 20000.0f, 7000.0f);
        hfreq (pid::hxEqLoF, "Chord Reverb EQ Low Freq", 40.0f, 800.0f, 150.0f);
        hfreq (pid::hxEqMiF, "Chord Reverb EQ Mid Freq", 200.0f, 8000.0f, 1000.0f);
        hfreq (pid::hxEqHiF, "Chord Reverb EQ High Freq", 1500.0f, 16000.0f, 7000.0f);
        for (auto* e : { &pid::hxEqLoG, &pid::hxEqMiG, &pid::hxEqHiG })
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { *e, 1 }, String (*e == pid::hxEqLoG ? "Chord Reverb EQ Low Gain" : *e == pid::hxEqMiG ? "Chord Reverb EQ Mid Gain" : "Chord Reverb EQ High Gain"),
                                                          NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
                                                          AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; })));
        bl (pid::hxRevExt, "ARA Extended Reverb", false);
        fl (pid::hxDlyMix, "Harmonic Delay Mix", 0, 100, 35, pct);
        fl (pid::hxDlyFb, "Harmonic Delay Feedback", 0, 90, 50, pct);
        fl (pid::hxDlyDuck, "Harmonic Delay Ducking", 0, 100, 40, pct);
        ch (pid::hxDlyDivL, "Harmonic Delay Rate L", choices::hxDivs, 2);
        ch (pid::hxDlyDivR, "Harmonic Delay Rate R", choices::hxDivs, 1);
        ch (pid::hxDlyMode, "Harmonic Delay Mode", choices::hxModes, 0);   // 0 = RANDOM (Standard), 1 = FEST
        ch (pid::hxDlyRoleL, "Harmonic Delay Voice L", choices::hxRoles, 0);
        ch (pid::hxDlyRoleR, "Harmonic Delay Voice R", choices::hxRoles, 3);
        ch (pid::hxDlyOct, "Harmonic Delay Range", choices::hxOcts, 0);
        bl (pid::hxDlyOrbit, "Harmonic Delay Orbit", false);
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::hxDlyOrbitRate, 1 }, "Harmonic Delay Orbit Speed", NormalisableRange<float> (0.03f, 1.0f, 0.01f, 0.5f), 0.08f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " Hz"; })));
        fl (pid::hxRevMix, "Chord Reverb Mix", 0, 100, 40, pct);
        fl (pid::hxRevSize, "Chord Reverb Size", 0, 100, 60, pct);
        fl (pid::hxRevDuck, "Chord Reverb Ducking", 0, 100, 30, pct);
        fl (pid::hxRevVocal, "Chord Reverb Vocal Level", 0, 100, 100, pct);   // Stimm-Hall
        fl (pid::hxRevSynth, "Chord Reverb Synth Level", 0, 100, 0, pct);    // Synth-Glide (GLIDE PAD)
        ch (pid::hxRevVoicing, "Chord Reverb Voicing", choices::hxVoicings, 0);
        ch (pid::hxRevGlideDiv, "Chord Reverb Glide", choices::hxGlideDivs, 1);
        ch (pid::hxRevType, "Chord Reverb Type", choices::hxRevTypes, 0);
        bl (pid::hxRevOrbit, "Chord Reverb Orbit", false);
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::hxRevOrbitRate, 1 }, "Chord Reverb Orbit Speed", NormalisableRange<float> (0.03f, 1.0f, 0.01f, 0.5f), 0.12f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " Hz"; })));
    }
    // CREATIVE
    const char* cNames[] = { "Warm Octave", "Double Tracks", "Kinderchor", "Stadium Chant", "Monster Gang",
                             "Vinyl Ghost", "Rhythmic Gate", "Glide Reverb", "Reverse Hall" };
    for (int i = 0; i < km::cfCount; ++i) fl (pid::creative[i], cNames[i], 0, 100, 0, pct);
    for (int i = 0; i < km::cfCount; ++i) bl (pid::creative[i] + "Solo", String (cNames[i]) + " Solo", false);
    for (int i = 0; i < km::cfCount; ++i) bl (pid::creative[i] + "On", String (cNames[i]) + " On", false);
    ch (pid::cRevDiv,  "Reverse Hall Length", choices::revDiv, 1);
    ch (pid::cGateDiv, "Rhythmic Gate Rate", choices::gateDiv, 2);
    {   // GLIDE REVERB
        auto sec = [] (float v, int) { return String (v, v < 10.0f ? 1 : 0) + " s"; };
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::cGlideLen, 1 }, "Glide Reverb Length", NormalisableRange<float> (0.5f, 10.0f, 0.1f, 0.6f), 4.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (sec)));
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::cGlideDepth, 1 }, "Glide Reverb Depth", NormalisableRange<float> (0.0f, 12.0f, 1.0f), 7.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v < 0.5f ? String ("0 ST") : "-" + String (roundToInt (v)) + " ST"; })));
        fl (pid::cGlideStart, "Glide Reverb Start (of length)", 0, 100, 25, pct);
        auto stS = [] (float v, int) { return String (roundToInt (v)) + " ST"; };
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::cMonsterL, 1 }, "Monster Gang Left Pitch", NormalisableRange<float> (-12.0f, -1.0f, 1.0f), -3.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (stS)));
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::cMonsterR, 1 }, "Monster Gang Right Pitch", NormalisableRange<float> (-12.0f, -1.0f, 1.0f), -6.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (stS)));
        fl (pid::cGlideTempo, "Glide Reverb Glide Time (of rest)", 0, 100, 60, pct);
        auto hzS = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 1) + " kHz" : String (roundToInt (v)) + " Hz"; };
        auto freq = [&] (const String& id, const char* name, float lo, float hi, float def)
        { L.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 1.0f, 0.25f), def, AudioParameterFloatAttributes().withStringFromValueFunction (hzS))); };
        freq (pid::cGlideLC, "Glide Reverb Low Cut", 20.0f, 2000.0f, 180.0f);
        freq (pid::cGlideHC, "Glide Reverb High Cut", 100.0f, 20000.0f, 12000.0f);
        freq (pid::cOctLC, "Warm Octave Low Cut", 20.0f, 1000.0f, 50.0f);
        freq (pid::cOctHC, "Warm Octave High Cut", 100.0f, 20000.0f, 6000.0f);
    }
    ch (pid::cOctMode, "Warm Octave Mode", choices::octMode, 1);
    ch (pid::cChoirNote, "Kinderchor Octave Limit", choices::choirNotes(), 69 - choices::choirFirstMidi);
    bl (pid::cPitchOn, "Pitchdown GO", false);
    ch (pid::cPitchMode, "Pitchdown Mode", choices::pitchMode, 0);
    ch (pid::cPitchTime, "Pitchdown Time", choices::pitchTime, 2);
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::cPitchDepth, 1 }, "Pitchdown Depth", NormalisableRange<float> (1.0f, 12.0f, 1.0f), 5.0f,
                                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return "-" + String (roundToInt (v)) + " ST"; })));
    fl (pid::cPitchLevel, "Pitchdown Dub Level", 0, 100, 70, pct);
    // MANUAL EQ (Fenster über den Knopf unter dem Kompressor)
    {
        bl (pid::eqOn, "Manual EQ On", true);
        bl (pid::eqAuto, "Manual EQ Auto Gain", false);
        fl (pid::eqOut, "Manual EQ Output", -24, 24, 0, db);
        const StringArray types { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt" };
        StringArray slopes; for (int s : km::eq::kSlopes) slopes.add (String (s) + " dB/oct");
        auto hz = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz"; };
        const NormalisableRange<float> fr (20.0f, 20000.0f,
            [] (float s, float e, float v) { return s * std::pow (e / s, v); },
            [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
            [] (float s, float e, float v) { return jlimit (s, e, v); });
        const NormalisableRange<float> qr (0.1f, 18.0f,
            [] (float s, float e, float v) { return s * std::pow (e / s, v); },
            [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
            [] (float s, float e, float v) { return jlimit (s, e, v); });
        static const float defHz[km::eq::kBands] = { 80, 200, 500, 1000, 2500, 5000, 10000, 16000 };
        for (int i = 0; i < km::eq::kBands; ++i)
        {
            const String n = "EQ " + String (i + 1) + " ";
            bl (pid::eqB (i, "On"), n + "On", false);
            ch (pid::eqB (i, "Type"), n + "Type", types, 0);
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqB (i, "Freq"), 1 }, n + "Freq", fr, defHz[i], AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqB (i, "Gain"), 1 }, n + "Gain", NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f,
                                                          AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; })));
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqB (i, "Q"), 1 }, n + "Q", qr, 0.71f, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 2); })));
            ch (pid::eqB (i, "Slope"), n + "Slope", slopes, 3);
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqB (i, "DynR"), 1 }, n + "Dynamic Range", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f,
                                                          AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return std::abs (v) < 0.05f ? String ("off") : (v > 0 ? "+" : "") + String (v, 1) + " dB"; })));
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqB (i, "DynT"), 1 }, n + "Dynamic Threshold", NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -30.0f,
                                                          AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
            ch (pid::eqB (i, "Mode"), n + "Mode", StringArray { "Static", "Dynamic", "Spectral" }, 0);
        }
        // Regler-Ansicht: LOW CUT, LOW, MID 1, MID 2, HIGH, HIGH CUT
        {
            auto lr = [] (float a, float b, float c) { NormalisableRange<float> r (a, b, 0.0f); r.setSkewForCentre (c); return r; };
            auto gdb = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; });
            auto hzOff = [hz] (float lim, bool low) { return AudioParameterFloatAttributes().withStringFromValueFunction ([hz, lim, low] (float v, int n) { return (low ? v <= lim : v >= lim) ? String ("OFF") : hz (v, n); }); };
            bl (pid::eqView, "EQ Knob View", false);
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::kLcF, 1 }, "EQ Knob Low Cut", lr (20.0f, 500.0f, 90.0f), 20.0f, hzOff (20.5f, true)));
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::kHcF, 1 }, "EQ Knob High Cut", lr (1500.0f, 20000.0f, 8000.0f), 20000.0f, hzOff (19900.0f, false)));
            auto band = [&] (const String& g, const String& f, const String& sw, const String& name, float lo, float hi, float ctr, float def, const char* swName)
            {
                L.add (std::make_unique<AudioParameterFloat> (ParameterID { g, 1 }, "EQ Knob " + name + " Gain", NormalisableRange<float> (-15.0f, 15.0f, 0.01f), 0.0f, gdb));
                L.add (std::make_unique<AudioParameterFloat> (ParameterID { f, 1 }, "EQ Knob " + name + " Freq", lr (lo, hi, ctr), def, AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
                bl (sw, "EQ Knob " + name + " " + swName, false);
            };
            band (pid::kLoG, pid::kLoF, pid::kLoBell, "Low", 30.0f, 600.0f, 130.0f, 100.0f, "Bell");
            band (pid::kM1G, pid::kM1F, pid::kM1Nar, "Mid 1", 120.0f, 3000.0f, 600.0f, 400.0f, "Narrow");
            band (pid::kM2G, pid::kM2F, pid::kM2Nar, "Mid 2", 500.0f, 10000.0f, 2500.0f, 2500.0f, "Narrow");
            band (pid::kHiG, pid::kHiF, pid::kHiBell, "High", 1500.0f, 20000.0f, 7000.0f, 10000.0f, "Bell");
        }
        // RESONANZEN: FEST / DYNAMISCH / FOLGEN (Standard FOLGEN) + gelernte feste Kerben
        bl (pid::eqResoOn, "Resonances On", false);
        ch (pid::eqResoMode, "Resonances Mode", StringArray { "Fixed", "Dynamic", "Follow" }, 2);
        fl (pid::eqResoAmt, "Resonances Strength", 0, 300, 70, pct);   // Zwischenversion: bis 300 % zum Ausprobieren
        for (int i = 0; i < 6; ++i)
        {
            const String n = "Resonance " + String (i + 1) + " ";
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqRn (i, "F"), 1 }, n + "Freq", fr, 1000.0f, AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqRn (i, "G"), 1 }, n + "Depth", NormalisableRange<float> (-15.0f, 0.0f, 0.01f), 0.0f,
                                                          AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
            L.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqRn (i, "Q"), 1 }, n + "Q", NormalisableRange<float> (2.0f, 40.0f, 0.01f), 12.0f));
        }
    }
    ignoreUnused (bip);
    return L;
}

//==============================================================================
bool KMVocalPushProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != AudioChannelSet::mono() && out != AudioChannelSet::stereo()) return false;
    if (out != layouts.getMainInputChannelSet()) return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != AudioChannelSet::mono() && sc != AudioChannelSet::stereo()) return false;
    }
    return true;
}

int KMVocalPushProcessor::totalLatency() const
{
   #if JucePlugin_Enable_ARA
    if (isPlaybackRenderer() && ! isEditorView()) return 0;   // reine Wiedergabe-Instanz (Reaper Track-FX)
   #endif
    const double os = oversampler ? oversampler->getLatencyInSamples() : 0.0;
    return roundToInt (os + core.latencySamples() / 2.0) + postLatency.load() + preLatency.load() + harmonyLatency.load();
}

KMVocalPushProcessor::~KMVocalPushProcessor()
{
    // v20.5: Harmonie-Rechenthread ZUERST beenden. Er benutzt Teile dieses Objekts (Stimmenliste, Sperren, Protokoll),
    // die sonst schon abgebaut wären, während er noch läuft -> Speicherbeschädigung und spätere Abstürze
    harmony.shutdown();
    cancelPendingUpdate();
    if (choirLoader.joinable()) choirLoader.join();
    araTimer.reset();
   #if JucePlugin_Enable_ARA
    if (auto* d = araDocument()) d->removeRequest (this);
   #endif
}

#if JucePlugin_Enable_ARA
void KMVocalPushProcessor::didBindToARA() noexcept
{
    AudioProcessorARAExtension::didBindToARA();
    ++kmara::diag().binds;
    triggerAsyncUpdate();   // Latenz neu melden
    kmara::log (String ("Instanz ") + String::toHexString ((pointer_sized_int) this) + String (" an ARA gebunden (Wiedergabe: ") + (isPlaybackRenderer() ? "ja" : "nein")
                + ", Editor-Renderer: " + (isEditorRenderer() ? "ja" : "nein") + ", Ansicht: " + (isEditorView() ? "ja" : "nein") + ")");
}
#endif

void KMVocalPushProcessor::releaseResources()
{
    const SpinLock::ScopedLockType dl (dspLock);
    dspReady = false;
   #if JucePlugin_Enable_ARA
    releaseResourcesForARA();
   #endif
}

void KMVocalPushProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const SpinLock::ScopedLockType dl (dspLock);   // Audio-Verarbeitung wartet, bis alles vorbereitet ist
    dspReady = false;   // bis alles vorbereitet ist, darf die Kette nicht laufen
   #if JucePlugin_Enable_ARA
    prepareToPlayForARA (sampleRate, samplesPerBlock, getMainBusNumOutputChannels(), getProcessingPrecision());
   #endif
    araRing.setSize (2, (int) (sampleRate * 2.0) + samplesPerBlock); araRing.clear(); araRingPos = 0;
    araAligned.setSize (2, jmax (1, samplesPerBlock) * 2);
    araLocal.setSize (2, jmax (1, samplesPerBlock) * 2);
    baseRate = sampleRate;
    const auto numCh = (size_t) jmax (1, getTotalNumOutputChannels());
    oversampler = std::make_unique<dsp::Oversampling<float>> (numCh, 1, dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    osCapacity = jmax (1, samplesPerBlock);
    oversampler->initProcessing ((size_t) osCapacity);
    core.prepare (sampleRate * 2.0);
    harmonyCore.prepare (sampleRate); harmonyDbl.prepare (sampleRate);
    for (auto& d : araDbl) d.prepare (sampleRate);
    for (auto& c : araComp) c.prepare (sampleRate);
    harmonyVerb.prepare (sampleRate);
    popChoir.prepare (sampleRate); choirBuf.setSize (2, jmax (1, samplesPerBlock) * 2);
    harmonyVerb.configureCustom (1.45, 3.4, 6200, 30, 0.72, 1.2, 0.4);
    harmonyCoreBuf.setSize (2, jmax (1, samplesPerBlock) * 2);
    post.prepare (sampleRate);
    burpBank.prepare (sampleRate);
    burpStage.setBank (&burpBank);
    burpStage.prepare (sampleRate);
    denoiser.prepare (sampleRate);
    dnDelta.setSize (2, jmax (1, samplesPerBlock) * 2); dnDelta.clear();
    { int rs = 1; while (rs < (int) (sampleRate * 4.0) + samplesPerBlock) rs <<= 1;
      deltaRing.setSize (2, rs); deltaRing.clear(); deltaRingPos = 0; coreDeltaRing.setSize (2, rs); coreDeltaRing.clear(); coreDeltaPos = 0; deltaFade = 0.0f; }
    preLatency = burpStage.latencySamples() + denoiser.latencySamples();
    harmony.prepare (sampleRate, samplesPerBlock);
    harmonyBuf.setSize (2, jmax (1, samplesPerBlock) * 2);
    harmonyLatency = harmony.latencySamples();
    postLatency = post.latencySamples();
    setLatencySamples (totalLatency());
    dspReady = true;
}

void KMVocalPushProcessor::handleAsyncUpdate()
{
    // Pitchdown ist durchgelaufen -> GO springt zurück
    if (pitchOffPending.exchange (false))
        if (auto* prm = apvts.getParameter (pid::cPitchOn)) prm->setValueNotifyingHost (0.0f);
    if (totalLatency() != getLatencySamples()) setLatencySamples (totalLatency());
}

void KMVocalPushProcessor::processBlock (AudioBuffer<float>& fullBuffer, MidiBuffer& midi)
{
    // Läuft gerade prepareToPlay/releaseResources (anderer Thread), diesen Block unverändert durchreichen
    const SpinLock::ScopedTryLockType dl (dspLock);
    if (! dl.isLocked()) return;
    // Sidechain (Beat) getrennt vom Hauptsignal
    auto buffer = getBusBuffer (fullBuffer, false, 0);
    const bool hasSc = getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled() && getBus (true, 1)->getNumberOfChannels() > 0;
    auto scBuf = hasSc ? getBusBuffer (fullBuffer, true, 1) : AudioBuffer<float>();
    ScopedNoDenormals noDenormals;
    for (int c = getMainBusNumInputChannels(); c < getMainBusNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    // ARA: Die Aufnahme kommt direkt aus dem Projekt; fertig berechnete Harmonien liegen schon bereit
    bool araHarm = false;
    const float* araHL = nullptr; const float* araHR = nullptr;
   #if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        const int em = engineMode ((int) get (pid::hMode));
        const bool wantHarm = get (pid::harmonyOn) > 0.5f && (em == km::harmony::modeKey || em == km::harmony::modeLead || (em == km::harmony::modeBeat && araBeatReady.load()));
        kmara::Mix mix;
        mix.harmonies = wantHarm;
        mix.humanize = get (pid::hHumanize) / 100.0f;
        mix.readers = araHum.data(); mix.xfade = araXf.data(); mix.noteNow = araNoteNow.data(); mix.doublers = araDbl.data();
        mix.comps = araComp.data(); mix.compression = get (pid::hComp) / 100.0f;
        for (int i = 0; i < km::harmony::kSlots; ++i) mix.wide[(size_t) i] = slotWide[(size_t) i].load();
        const float master = masterGain (get (pid::hMaster) / 100.0f);
        bool anySolo = false; for (int i = 0; i < km::harmony::kVisible; ++i) anySolo = anySolo || (get (pid::hSolo (i)) > 0.5f && get (pid::hOn (i)) > 0.5f);
        for (int i = 0; i < km::harmony::kSlots; ++i)
        {
            const uint64_t h = araHash[(size_t) i].load();
            const int ps = paramSlot (i);
            const float lv = get (pid::hLvl (ps)) / 100.0f;
            const bool audible = ! anySolo || get (pid::hSolo (ps)) > 0.5f;
            const float g = (h != 0 && audible && slotOnParam (i)) ? (float) km::harmony::voiceGain (lv) * master : 0.0f;
            const double ang = (slotPanParam (i) / 100.0 * 0.5 + 0.5) * MathConstants<double>::halfPi;
            mix.hash[(size_t) i] = h;
            mix.fallback[(size_t) i] = araFallback[(size_t) i].load();
            mix.gl[(size_t) i] = (float) (g * std::cos (ang) * 1.4142);
            mix.gr[(size_t) i] = (float) (g * std::sin (ang) * 1.4142);
        }
        auto* r = getPlaybackRenderer<kmara::Renderer>();
        if (r != nullptr)
        {
            processBlockForARA (buffer, isRealtime(), getPlayHead());     // Aufnahme aus dem Projekt
            ++araBlocks;
            if (! isEditorView()) return;   // Reaper Track-FX: diese unsichtbare Instanz spielt nur die Aufnahme ab
        }
        if (wantHarm)
            if (auto* doc = araDocument())
            {
                const int nn = buffer.getNumSamples();
                if (araLocal.getNumSamples() < nn) araLocal.setSize (2, nn, false, false, true);
                araLocal.clear();
                bool isPlaying = false; long long tis = 0;
                if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) { isPlaying = pos->getIsPlaying(); tis = pos->getTimeInSamples().orFallback (0); }
                if (! isPlaying) araNoteNow.fill (-1);
                if (isPlaying)
                {
                    const auto* regs = r != nullptr ? &r->getPlaybackRegions() : nullptr;
                    doc->renderHarmony (regs, (double) tis / getSampleRate(), getSampleRate(), nn, araLocal.getWritePointer (0), araLocal.getWritePointer (1), mix);
                }
                if (r == nullptr) { araPlayhead = isPlaying ? (double) tis / getSampleRate() : -1.0; ++araBlocks; }
                araHarm = true;
                araHL = araLocal.getReadPointer (0); araHR = araLocal.getReadPointer (1);
            }
    }
   #endif

    double bpm = 120.0, ppq = blockPpq;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            if (auto q = pos->getPpqPosition()) ppq = *q;
        }
    blockPpq = ppq + buffer.getNumSamples() * bpm / 60.0 / baseRate;   // für Hosts ohne Position

    km::ChainParams p;
    p.push = get (pid::push) / 100.0f + (get (pid::pushX) > 0.5f ? 1.0f : 0.0f);   // EXTREME: 100 .. 200 %
    p.pushKnob = get (pid::push) / 100.0f;
    p.compType = choices::compEngine[jlimit (0, 2, (int) get (pid::compType))];   p.gainDb = get (pid::gain);   p.tone = get (pid::tone) / 100.0f;
    p.body = jlimit (-1.0f, 2.0f, get (pid::body) / 100.0f + (get (pid::bodyX) > 0.5f ? 1.0f : 0.0f));   // LOW END+: 0 .. 200 %
    p.outputDb = get (pid::output);   p.mix = get (pid::mix) / 100.0f; p.limiter = get (pid::limiter) > 0.5f;
    p.cleanOn = get (pid::cleanOn) > 0.5f; p.colorOn = get (pid::colorOn) > 0.5f; p.spaceOn = get (pid::spaceOn) > 0.5f;
    p.satOn = get (pid::satOn) > 0.5f; p.lofiOn = get (pid::lofiOn) > 0.5f; p.dblOn = get (pid::dblOn) > 0.5f;
    p.lift = get (pid::lift) / 100.0f;   p.tame = get (pid::tame) / 100.0f;
    p.deess = get (pid::deess) / 100.0f; p.deharsh = get (pid::deharsh) / 100.0f; p.dereverb = get (pid::dereverb) / 100.0f;
    p.depop = get (pid::depop) / 100.0f; p.breath = get (pid::breath) / 100.0f;
    p.dDeess = get (pid::dDeess) > 0.5f; p.dBreath = get (pid::dBreath) > 0.5f; p.dDereverb = get (pid::dDereverb) > 0.5f; p.dDepop = get (pid::dDepop) > 0.5f;
    p.harshLo = get (pid::harshLo); p.harshHi = get (pid::harshHi);
    p.chainOn = get (pid::chainOn) > 0.5f;
    // MANUAL EQ (Zeiger einmal suchen, dann nur noch lesen)
    {
        p.eqOn = get (pid::eqOn) > 0.5f; p.eqAuto = get (pid::eqAuto) > 0.5f; p.eqOutDb = get (pid::eqOut);
        for (int i = 0; i < km::eq::kBands && i < (int) eqPtrs.size(); ++i)
        {
            auto& b = p.eqBands[(size_t) i]; const auto& e = eqPtrs[(size_t) i];
            b.on = e[0]->load() > 0.5f; b.type = (int) e[1]->load(); b.freq = e[2]->load(); b.gainDb = e[3]->load(); b.q = e[4]->load();
            b.slope = (int) e[5]->load(); b.dynRange = e[6]->load(); b.dynThr = e[7]->load(); b.mode = (int) e[8]->load();
        }
        if (get (pid::eqView) > 0.5f)
        {   // Regler-Ansicht: ihre sechs Bänder ersetzen die Kurven-Bänder
            for (auto& b : p.eqBands) { b = {}; b.on = false; }
            auto& lc = p.eqBands[0]; lc.on = get (pid::kLcF) > 20.5f; lc.type = km::eq::LowCut; lc.freq = get (pid::kLcF); lc.q = 0.71; lc.slope = 2;
            auto mk = [&] (int i, int type, float f, float g, double q) { auto& b = p.eqBands[(size_t) i]; b.on = std::abs (g) > 0.01f; b.type = type; b.freq = f; b.gainDb = g; b.q = q; };
            const bool loBell = get (pid::kLoBell) > 0.5f, hiBell = get (pid::kHiBell) > 0.5f;
            mk (1, loBell ? km::eq::Bell : km::eq::LowShelf, get (pid::kLoF), get (pid::kLoG), loBell ? 0.9 : 0.71);
            mk (2, km::eq::Bell, get (pid::kM1F), get (pid::kM1G), get (pid::kM1Nar) > 0.5f ? 2.2 : 0.7);
            mk (3, km::eq::Bell, get (pid::kM2F), get (pid::kM2G), get (pid::kM2Nar) > 0.5f ? 2.2 : 0.7);
            mk (4, hiBell ? km::eq::Bell : km::eq::HighShelf, get (pid::kHiF), get (pid::kHiG), hiBell ? 0.9 : 0.71);
            auto& hc = p.eqBands[5]; hc.on = get (pid::kHcF) < 19900.0f; hc.type = km::eq::HighCut; hc.freq = get (pid::kHcF); hc.q = 0.71; hc.slope = 1;
        }
        p.eqResoOn = get (pid::eqResoOn) > 0.5f; p.eqResoMode = (int) get (pid::eqResoMode); p.eqResoAmt = get (pid::eqResoAmt) / 100.0f;
        for (int i = 0; i < 6 && i < (int) rnPtrs.size(); ++i) { p.eqRnF[(size_t) i] = rnPtrs[(size_t) i][0]->load(); p.eqRnG[(size_t) i] = rnPtrs[(size_t) i][1]->load(); p.eqRnQ[(size_t) i] = rnPtrs[(size_t) i][2]->load(); }
        p.eqSolo = eqSolo.load(); p.eqSoloHz = eqSoloHz.load(); p.eqSoloQ = eqSoloQ.load();
    }
    p.compOn = get (pid::mainOn) > 0.5f;              // MAIN aus: Kompressor überbrücken (gleiche Laufzeit)
    p.satType = choices::satTypeToDsp ((int) get (pid::satType)); p.satAmt = get (pid::satAmt) / 100.0f;
    p.lofiType = (int) get (pid::lofiType); p.lofiAmt = get (pid::lofiAmt) / 100.0f; p.width = get (pid::width) / 100.0f;
    p.dlyOn = get (pid::dlyOn) > 0.5f; p.dlyType = (int) get (pid::dlyType); p.dlyDiv = (int) get (pid::dlyDiv);
    p.dlyFb = get (pid::dlyFb) / 100.0f; p.dlyMix = get (pid::dlyMix) / 100.0f; p.dlyDuck = get (pid::dlyDuck) / 100.0f;
    p.dlyWidth = get (pid::dlyWidth) / 50.0f;
    const bool hfxMaster = get (pid::hfxOn) > 0.5f;
    const bool dlyExt = hfxMaster && get (pid::hxDlyExt) > 0.5f, revExt = hfxMaster && get (pid::hxRevExt) > 0.5f;
    p.dlyOn = p.dlyOn && ! dlyExt;      // ARA EXTENDED: Harmonie-Delay statt normalem Delay
    p.revOn = get (pid::revOn) > 0.5f; p.revType = (int) get (pid::revType); p.revSize = get (pid::revSize) / 100.0f;
    p.revOn = p.revOn && ! revExt;
    p.revMix = get (pid::revMix) / 100.0f; p.revDuck = get (pid::revDuck) / 100.0f;
    for (int i = 0; i < km::cfCount; ++i) { p.creative.level[(size_t) i] = get (pid::creative[i] + "On") > 0.5f ? get (pid::creative[i]) / 100.0f : 0.0f; p.creative.solo[(size_t) i] = get (pid::creative[i] + "Solo") > 0.5f; }
    p.creative.reverseDiv = (int) get (pid::cRevDiv);
    p.creative.gateDiv = (int) get (pid::cGateDiv);
    p.creative.glideLen = get (pid::cGlideLen); p.creative.glideDepth = get (pid::cGlideDepth);
    p.creative.monsterL = -get (pid::cMonsterL); p.creative.monsterR = -get (pid::cMonsterR);
    p.creative.glideStart = get (pid::cGlideStart) / 100.0f; p.creative.glideTempo = get (pid::cGlideTempo) / 100.0f;
    p.creative.glideLC = get (pid::cGlideLC); p.creative.glideHC = get (pid::cGlideHC); p.creative.octLC = get (pid::cOctLC); p.creative.octHC = get (pid::cOctHC); p.creative.bpm = bpm; p.creative.ppq = ppq;
    p.creative.enabled = get (pid::creativeOn) > 0.5f;
    p.creative.octaveWide = (int) get (pid::cOctMode) == 1;
    p.creative.choirLimitHz = choices::midiToHz (choices::choirFirstMidi + get (pid::cChoirNote));
    p.creative.pitchOn = get (pid::cPitchOn) > 0.5f; p.creative.pitchDub = (int) get (pid::cPitchMode) == 1;
    p.creative.pitchTime = (int) get (pid::cPitchTime); p.creative.pitchDepth = get (pid::cPitchDepth); p.creative.pitchLevel = get (pid::cPitchLevel) / 100.0f;
    p.bpm = bpm;
    core.setParams (p);
    post.setParams (p);

    // ENTRAUSCHER: ganz vorne, damit auch Harmonien und alles Weitere das saubere Signal bekommen
    const bool dnDeltaOn = get (pid::dDenoise) > 0.5f;
    if (deltaRing.getNumSamples() > 0)
    {
        const int nn = buffer.getNumSamples();
        if (dnDelta.getNumSamples() < nn) dnDelta.setSize (2, nn, false, false, true);
        float* dl = dnDelta.getWritePointer (0); float* dr = dnDelta.getWritePointer (1);
        denoiser.process (buffer.getWritePointer (0), buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr, nn,
                          get (pid::denoise) / 100.0f, get (pid::cleanOn) > 0.5f, dl, dr);
        if (buffer.getNumChannels() < 2) dnDelta.copyFrom (1, 0, dnDelta, 0, 0, nn);
        const int R = deltaRing.getNumSamples();
        auto* wl = deltaRing.getWritePointer (0); auto* wr = deltaRing.getWritePointer (1);
        for (int i = 0; i < nn; ++i) { wl[deltaRingPos] = dnDeltaOn ? dl[i] : 0.0f; wr[deltaRingPos] = dnDeltaOn ? dr[i] : 0.0f; deltaRingPos = (deltaRingPos + 1) & (R - 1); }
        meters.denoiseDb = (float) denoiser.reductionDb(); meters.denoiseBreath = (float) denoiser.breathiness();
    }

    // NICHT DRÜCKEN: Rülpser vor der gesamten Effektkette einstreuen
    {
        float* pre[2] = { buffer.getWritePointer (0), buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr };
        burpStage.process (pre, jmin (buffer.getNumChannels(), 2), buffer.getNumSamples(), get (pid::burpOn) > 0.5f, get (pid::burpAmt) / 100.0f);
        const int bl = burpStage.latencySamples() + denoiser.latencySamples();
        if (bl != preLatency.load()) { preLatency = bl; triggerAsyncUpdate(); }
    }

    // HARMONY: KI-Stimmen aus der Leadstimme (vor der Kette – die Harmonien laufen danach durch dieselbe Kette)
    float* base[2] = { buffer.getWritePointer (0), buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr };
    const int nS = buffer.getNumSamples();
    if (harmonyBuf.getNumSamples() < nS) harmonyBuf.setSize (2, nS, false, false, true);
    {
        km::HarmonyEngine::Params hp;
        hp.enabled = get (pid::harmonyOn) > 0.5f && ! araHarm;    // im ARA-Modus kommt TONART aus der Hintergrundberechnung
        hp.mode = engineMode ((int) get (pid::hMode));
        hp.keyTonic = keyTonic ((int) get (pid::hKeyNote), (int) get (pid::hKeyAcc)); hp.keyMinor = get (pid::hKeyMinor) > 0.5f;
        hp.master = masterGain (get (pid::hMaster) / 100.0f); hp.feeling = get (pid::hFeeling) / 100.0f; hp.humanize = get (pid::hHumanize) / 100.0f; hp.compression = get (pid::hComp) / 100.0f;
        const uint32_t mask = slotMask.load();
        bool anySolo = false; for (int i = 0; i < km::harmony::kVisible; ++i) anySolo = anySolo || (get (pid::hSolo (i)) > 0.5f && get (pid::hOn (i)) > 0.5f);
        for (int i = 0; i < km::harmony::kSlots; ++i)
        {
            auto& sl = hp.slot[(size_t) i];
            sl.wide = slotWide[(size_t) i].load();
            const int ps = paramSlot (i);
            sl.kind = slotKindA[(size_t) i].load();
            sl.on = ((mask >> i) & 1u) != 0 && slotOnParam (i);
            sl.level = (! anySolo || get (pid::hSolo (ps)) > 0.5f) ? get (pid::hLvl (ps)) / 100.0f : 0.0f; sl.pan = slotPanParam (i) / 100.0f;
            sl.octave = (int) get (pid::hOct (ps)) - 1; sl.interval = (int) get (pid::hInt (ps)); sl.midiNote = (int) get (pid::hMidi (ps)); sl.noteMask = (int) get (pid::hMask (ps));
            hp.female[(size_t) i] = (femaleMask.load() >> i) & 1u;
        }
        harmony.setParams (hp);
        harmony.setNonRealtime (isNonRealtime());
        for (const auto meta : midi)
        {
            const auto msg = meta.getMessage();
            if (msg.isNoteOn()) harmony.midiNote (msg.getNoteNumber(), true);
            else if (msg.isNoteOff()) harmony.midiNote (msg.getNoteNumber(), false);
            else if (msg.isAllNotesOff() || msg.isAllSoundOff()) harmony.allNotesOff();
        }
        const float* scL = hasSc && scBuf.getNumChannels() > 0 ? scBuf.getReadPointer (0) : nullptr;
        const float* scR = hasSc && scBuf.getNumChannels() > 1 ? scBuf.getReadPointer (1) : nullptr;
        harmony.process (base[0], base[1] != nullptr ? base[1] : base[0], buffer.getNumChannels(), nS, scL, scR,
                         harmonyBuf.getWritePointer (0), harmonyBuf.getWritePointer (1));
        const int hl = harmony.latencySamples();
        if (hl != harmonyLatency.load()) { harmonyLatency = hl; triggerAsyncUpdate(); }
    }

    // CORE mit 2x Oversampling (nur wenn prepareToPlay vollständig gelaufen ist, sonst Signal unverändert durchreichen)
    if (dspReady.load() && oversampler != nullptr)
    {
        // Größerer Block als angekündigt: Oversampler erweitern, sonst schreibt er über sein Pufferende hinaus
        if (buffer.getNumSamples() > osCapacity)
        {
            osCapacity = buffer.getNumSamples();
            oversampler->initProcessing ((size_t) osCapacity);
            if (! warnedBigBlock.exchange (true))
                harmonyLog ("Hinweis: Reaper schickte einen größeren Block (" + String (osCapacity) + " Samples) als angekündigt – Oversampler erweitert");
        }
        dsp::AudioBlock<float> block (buffer);
        auto up = oversampler->processSamplesUp (block);
        const int numCh = (int) up.getNumChannels();
        float* chans[2] = { up.getChannelPointer (0), numCh > 1 ? up.getChannelPointer (1) : nullptr };
        core.process (chans, jmin (numCh, 2), (int) up.getNumSamples(), chainMeters);
        if (const int cl = core.latencySamples(); cl != coreLatSeen) { coreLatSeen = cl; triggerAsyncUpdate(); }   // MANUAL EQ: Vorschau an/aus
        if (core.inputRider().damaged.exchange (false))
            harmonyLog ("Diagnose: Speicher der LEAD-Kette (Input Rider) war beschädigt und wurde neu angelegt – " + String (core.inputRider().damageInfo));
        oversampler->processSamplesDown (block);
    }
    else if (! warnedNotReady.exchange (true))
    {
        harmonyLog ("Hinweis: Verarbeitung lief vor der Vorbereitung (prepareToPlay) – Signal wurde unverändert durchgereicht");
    }
    // DELTA (CLEAN UP): die Kette liefert jetzt nur das Herausgenommene -> merken, am Ende ohne Hall/Effekte ausgeben
    const bool coreDeltaOn = p.dDeess || p.dBreath || p.dDereverb || p.dDepop;
    if (coreDeltaRing.getNumSamples() > 0)
    {
        const int nn = buffer.getNumSamples(), R = coreDeltaRing.getNumSamples();
        auto* wl = coreDeltaRing.getWritePointer (0); auto* wr = coreDeltaRing.getWritePointer (1);
        const float* bl = buffer.getReadPointer (0); const float* br = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : bl;
        for (int i = 0; i < nn; ++i) { wl[coreDeltaPos] = coreDeltaOn ? bl[i] : 0.0f; wr[coreDeltaPos] = coreDeltaOn ? br[i] : 0.0f; coreDeltaPos = (coreDeltaPos + 1) & (R - 1); }
    }

    // Akkord-Kontext (ARA/Chord Detector, Tonart, Tempo) für HARMONIC FX und POP CHOIR
    km::hfx::Context hc;
    {
        hc.bpm = bpm;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                hc.playing = pos->getIsPlaying();
                if (auto ts = pos->getTimeInSeconds()) hc.t0 = *ts; else hc.t0 = (double) pos->getTimeInSamples().orFallback (0) / baseRate;
                // Das Signal, das jetzt bei HARMONIC FX ankommt, ist durch Entrauscher, Kette und Harmonien schon verzögert:
                // Akkord für genau diese Stelle nehmen (sonst kommen die Akkordwechsel um die Plugin-Latenz zu früh)
                hc.t0 -= (double) jmax (0, totalLatency() - postLatency.load()) / baseRate;
            }
        if (auto tl = std::atomic_load (&chordTlAudio); tl != nullptr && hc.playing)
        {
            const auto& sg = tl->segs;
            auto it = std::lower_bound (sg.begin(), sg.end(), hc.t0 - 4.0, [] (const kmchord::Segment& a, double t) { return a.end < t; });
            for (; it != sg.end() && hc.nseg < (int) hc.segs.size() && it->start < hc.t0 + 30.0; ++it)
                hc.segs[(size_t) hc.nseg++] = { it->start, it->end, it->chord };
        }
        hc.keyTonic = keyTonic ((int) get (pid::hKeyNote), (int) get (pid::hKeyAcc)); hc.keyMinor = get (pid::hKeyMinor) > 0.5f;
    }
    // Harmonien durch dieselbe Kette (Kompressor, De-Esser, Ton …) und auf die Laufzeit der Leadstimme ausrichten
    const float* hmL = nullptr; const float* hmR = nullptr;
    {
        const float* hsL = nullptr; const float* hsR = nullptr; int preD = 0;
        if (harmony.isActive()) { hsL = harmonyBuf.getReadPointer (0); hsR = harmonyBuf.getReadPointer (1); }
        else if (araHarm && araHL != nullptr) { hsL = araHL; hsR = araHR; preD = preLatency.load(); }
        if (hsL != nullptr && araRing.getNumSamples() > 0)
        {
            if (harmonyCoreBuf.getNumSamples() < nS) harmonyCoreBuf.setSize (2, nS, false, false, true);
            if (araAligned.getNumSamples() < nS) araAligned.setSize (2, nS, false, false, true);
            harmonyCoreBuf.copyFrom (0, 0, hsL, nS); harmonyCoreBuf.copyFrom (1, 0, hsR, nS);
            auto hpar = p; hpar.dblOn = false; hpar.width = 0.0f;   // Ketten-Doubler nur auf die Hauptstimme
            hpar.eqOn = false;                                       // MANUAL EQ nur auf die Hauptstimme
            hpar.compOn = false;                                     // Harmonien: eigene Kompression pro Stimme (Fader KOMPRESSION) statt PUSH
            hpar.dDeess = hpar.dBreath = hpar.dDereverb = hpar.dDepop = false;
            harmonyCore.setParams (hpar);
            float* hc[2] = { harmonyCoreBuf.getWritePointer (0), harmonyCoreBuf.getWritePointer (1) };
            if (dspReady.load()) harmonyCore.process (hc, 2, nS, harmonyMeters);
            else harmonyCoreBuf.clear();
            if (harmonyCore.inputRider().damaged.exchange (false))
                harmonyLog ("Diagnose: Speicher der HARMONIE-Kette (Input Rider) war beschädigt und wurde neu angelegt – " + String (harmonyCore.inputRider().damageInfo));
            const double os = oversampler ? oversampler->getLatencyInSamples() : 0.0;
            const int leadLat = roundToInt (os + core.latencySamples() / 2.0);
            const int R = araRing.getNumSamples();
            const int D = jlimit (0, R - 1, preD + jmax (0, leadLat - harmonyCore.latencySamples()));
            auto* rl = araRing.getWritePointer (0); auto* rr = araRing.getWritePointer (1);
            auto* ol = araAligned.getWritePointer (0); auto* orr = araAligned.getWritePointer (1);
            for (int i = 0; i < nS; ++i)
            {
                rl[araRingPos] = hc[0][i]; rr[araRingPos] = hc[1][i];
                const int rp = (araRingPos - D + R) % R;
                ol[i] = rl[rp]; orr[i] = rr[rp];
                araRingPos = (araRingPos + 1) % R;
            }
            // eigener Harmony-Doubler (gleicher Algorithmus wie der Doubler in der Kette)
            const double hd = get (pid::hDoubler) / 100.0;
            for (int i = 0; i < nS; ++i) { double l = ol[i], r = orr[i]; harmonyDbl.process (l, r, 2, hd); ol[i] = (float) l; orr[i] = (float) r; }
            hmL = ol; hmR = orr;
        }
        // POP CHOIR: Akkord-Fläche aus den Chor-Samples, kommt zu den Harmonien (geht mit in REVERB+, Delay und Hall)
        {
            const int cs = choirSlotA.load();
            km::choir::PopChoir::Params cp;
            if (cs >= 0)
            {
                bool solo = false; for (int i = 0; i < km::harmony::kVisible; ++i) solo = solo || (get (pid::hSolo (i)) > 0.5f && get (pid::hOn (i)) > 0.5f);
                cp.on = get (pid::harmonyOn) > 0.5f && get (pid::hOn (cs)) > 0.5f && (! solo || get (pid::hSolo (cs)) > 0.5f);
                cp.gain = (float) (km::harmony::voiceGain (get (pid::hLvl (cs)) / 100.0f) * masterGain (get (pid::hMaster) / 100.0f) * 1.4);
                cp.pan = get (pid::hPan (cs)) / 100.0f;
            }
            popChoir.setBank (std::atomic_load (&choirBank));
            popChoir.setBlock (hc, cp);
            if (cp.on || popChoir.active())
            {
                if (araAligned.getNumSamples() < nS) araAligned.setSize (2, nS, false, false, true);
                if (hmL == nullptr) araAligned.clear();
                auto* ol = araAligned.getWritePointer (0); auto* orr = araAligned.getWritePointer (1);
                const float* inL = buffer.getReadPointer (0); const float* inR = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : inL;
                const float* sc0 = hasSc && scBuf.getNumChannels() > 0 ? scBuf.getReadPointer (0) : nullptr;
                const float* sc1 = hasSc && scBuf.getNumChannels() > 1 ? scBuf.getReadPointer (1) : sc0;
                double acc = 0;
                for (int i = 0; i < nS; ++i)
                {
                    double l = 0, r = 0;
                    popChoir.process (0.5 * (inL[i] + inR[i]), sc0 != nullptr ? 0.5 * (sc0[i] + sc1[i]) : 0.0, l, r);
                    ol[i] += (float) l; orr[i] += (float) r; acc += l * l + r * r;
                }
                if (cs >= 0) harmony.status.level[(size_t) cs] = (float) std::sqrt (acc / (2.0 * jmax (1, nS)));
                hmL = ol; hmR = orr;
            }
        }
        // REVERB+: großer Extra-Hall nur auf den Chor (geht danach mit in Delay/Hall der Kette)
        const float rp = get (pid::hReverbPlus) / 100.0f;
        if (hmL != nullptr && (rp > 0.0f || harmonyVerb.wetLevel() > 1e-6))
        {
            auto* ol = araAligned.getWritePointer (0); auto* orr = araAligned.getWritePointer (1);
            const double mixv = 1.3 * std::pow ((double) rp, 1.5);
            for (int i = 0; i < nS; ++i)
            {
                double l = 0, r = 0;
                harmonyVerb.process (ol[i], orr[i], 2, l, r, mixv, 0.0);
                ol[i] += (float) l; orr[i] += (float) r;
            }
        }
    }

    // POST (Creative, Space, Limiter) mit Basisrate; Harmonien kommen nach Creative, vor Delay/Hall dazu
    bool anySoloOn = false; for (int i = 0; i < km::harmony::kVisible; ++i) anySoloOn = anySoloOn || (get (pid::hSolo (i)) > 0.5f && get (pid::hOn (i)) > 0.5f);
    {   // HARMONIC FX: Akkorde (ARA/Chord Detector, sonst live aus dem Sidechain, sonst Tonart) und Einstellungen
        km::hfx::DelayParams hd; km::hfx::ReverbParams hr;
        hd.on = dlyExt;                      // ARA EXTENDED an = Harmonie-Delay statt normalem Delay
        hd.mix = get (pid::hxDlyMix) / 100.0f; hd.fb = get (pid::hxDlyFb) / 100.0f; hd.duck = get (pid::hxDlyDuck) / 100.0f;
        hd.divL = (int) get (pid::hxDlyDivL); hd.divR = (int) get (pid::hxDlyDivR); hd.mode = (int) get (pid::hxDlyMode) == 0 ? 1 : 0;
        hd.roleL = (int) get (pid::hxDlyRoleL); hd.roleR = (int) get (pid::hxDlyRoleR); hd.octaves = (int) get (pid::hxDlyOct) + 1;
        hd.orbit = get (pid::hxDlyOrbit) > 0.5f; hd.orbitRate = get (pid::hxDlyOrbitRate); hd.hp = get (pid::hxDlyHp); hd.lp = get (pid::hxDlyLp);
        hr.on = revExt;
        hr.mix = get (pid::hxRevMix) / 100.0f; hr.size = get (pid::hxRevSize) / 100.0f; hr.duck = get (pid::hxRevDuck) / 100.0f;
        hr.voicing = (int) get (pid::hxRevVoicing); hr.character = 0; hr.glide = (float) (choices::hxGlideBeats[jlimit (0, 5, (int) get (pid::hxRevGlideDiv))] * 60.0 / jmax (30.0, bpm));
        hr.future = false; hr.algo = choices::hxRevAlgo[jlimit (0, 2, (int) get (pid::hxRevType))]; hr.tailGlide = true;
        { const float v = get (pid::hxRevVocal) / 100.0f, s = get (pid::hxRevSynth) / 100.0f; hr.vocal = v * v; hr.synth = s * s; }   // gehörrichtige Fader
        hr.eqLoF = get (pid::hxEqLoF); hr.eqLoG = get (pid::hxEqLoG); hr.eqMiF = get (pid::hxEqMiF); hr.eqMiG = get (pid::hxEqMiG); hr.eqHiF = get (pid::hxEqHiF); hr.eqHiG = get (pid::hxEqHiG); hr.orbit = get (pid::hxRevOrbit) > 0.5f; hr.orbitRate = get (pid::hxRevOrbitRate);
        post.setHarmonicFx (hc, hd, hr);
        post.setFxOnly (get (pid::hxMuteLead) > 0.5f && get (pid::hfxOn) > 0.5f);
    }
    {
        const float* scMono = nullptr;
        if (hasSc && scBuf.getNumChannels() > 0)
        {
            hfxSc.setSize (1, nS, false, false, true);
            auto* d = hfxSc.getWritePointer (0);
            for (int i = 0; i < nS; ++i) d[i] = scBuf.getNumChannels() > 1 ? 0.5f * (scBuf.getSample (0, i) + scBuf.getSample (1, i)) : scBuf.getSample (0, i);
            scMono = d;
        }
        post.process (base, jmin (buffer.getNumChannels(), 2), nS, chainMeters, hmL, hmR, (get (pid::hLeadMute) > 0.5f || anySoloOn) && get (pid::harmonyOn) > 0.5f, scMono);
    }

    // DELTA-Abhören: statt des fertigen Signals nur das, was Entrauscher / CLEAN-UP-Module herausnehmen (zeitrichtig)
    {
        const bool anyDelta = dnDeltaOn || coreDeltaOn;
        if ((anyDelta || deltaFade > 0.0f) && deltaRing.getNumSamples() > nS && coreDeltaRing.getNumSamples() > nS)
        {
            const int R = deltaRing.getNumSamples(), RC = coreDeltaRing.getNumSamples();
            const int dnD = jlimit (0, R - nS - 1, totalLatency() - denoiser.latencySamples());
            const int cdD = jlimit (0, RC - nS - 1, post.latencySamples());
            const float step = 1.0f / (0.02f * (float) baseRate);
            const float* rl = deltaRing.getReadPointer (0); const float* rr = deltaRing.getReadPointer (1);
            const float* cl = coreDeltaRing.getReadPointer (0); const float* cr = coreDeltaRing.getReadPointer (1);
            float* ol = buffer.getWritePointer (0); float* orr = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
            for (int i = 0; i < nS; ++i)
            {
                deltaFade = jlimit (0.0f, 1.0f, deltaFade + (anyDelta ? step : -step));
                const int a = (deltaRingPos - nS + i - dnD + 2 * R) & (R - 1), b = (coreDeltaPos - nS + i - cdD + 2 * RC) & (RC - 1);
                const float xl = rl[a] + cl[b], xr = rr[a] + cr[b];
                ol[i] += deltaFade * (xl - ol[i]);
                if (orr != nullptr) orr[i] += deltaFade * (xr - orr[i]);
            }
        }
    }

    // Latenz geändert (Reverse Hall an/aus)? -> Host informieren (Message-Thread)
    const int pl = post.latencySamples();
    if (pl != postLatency.load()) { postLatency = pl; triggerAsyncUpdate(); }

    const auto& m = chainMeters;
    meters.grDown = m.grDownDb; meters.up = m.upDb; meters.rider = m.riderDb; meters.deess = m.deessDb; meters.dereverb = m.dereverbDb;
    meters.limit = m.limitDb; meters.sat = m.satActivity; meters.lofi = m.lofiLevel;
    meters.dly = m.dlyLevel; meters.dlyDuck = m.dlyDuckDb; meters.rev = m.revLevel; meters.revDuck = m.revDuckDb;
    meters.inPeak = m.inPeak; meters.outPeak = m.outPeak; meters.bpm = (float) bpm;
    for (int i = 0; i < km::cfCount; ++i) meters.creative[(size_t) i] = m.creative.level[(size_t) i];
    meters.popDb = m.popDb; meters.clickAct = m.clickAct; meters.breathDb = m.breathDb; meters.breathK = m.breathK;
    meters.pitch = m.creative.pitch; meters.choirLow = m.creative.choirLow; meters.net = m.netDb; meters.pitchProgress = m.creative.pitchProgress;
    if (m.creative.pitchFinished) { pitchOffPending = true; triggerAsyncUpdate(); }
    meters.latencyMs = roundToInt (1000.0 * totalLatency() / baseRate);

    // Vorhör-Ton der Tastatur: das Sample, passend gepitcht – nur solange die Taste gedrückt ist (kein Ausklingen)
    {
        const int pn = previewNote.load();
        if (pn >= 0 && pn != pvNote && ! previewBank.empty())
        {
            pvNote = pn; pvPos = 0; pvEnv = 0;
            pvSmp = &previewBank.front();
            for (auto& ps : previewBank) if (std::abs (ps.root - pn) < std::abs (pvSmp->root - pn)) pvSmp = &ps;
            pvStep = std::pow (2.0, (pn - pvSmp->root) / 12.0) * 48000.0 / baseRate;
        }
        if (pn < 0) pvNote = -1;
        if (pvSmp != nullptr && (pn >= 0 || pvEnv > 0.0))
        {
            const double att = 1.0 / (0.002 * baseRate), rel = 1.0 / (0.005 * baseRate);   // 2 ms rein, 5 ms raus
            const auto& d = pvSmp->data;
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                pvEnv = pn >= 0 ? jmin (1.0, pvEnv + att) : jmax (0.0, pvEnv - rel);
                const auto k = (size_t) pvPos;
                if (k + 1 >= d.size() || pvEnv <= 0.0) { pvEnv = 0.0; break; }
                const float fr = (float) (pvPos - (double) k);
                const float v = (float) pvEnv * 0.8f * (d[k] + fr * (d[k + 1] - d[k]));
                for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.getWritePointer (c)[i] += v;
                pvPos += pvStep;
            }
            if (pvEnv <= 0.0 && pn < 0) pvSmp = nullptr;
        }
    }
    for (size_t b = 0; b < m.harshCuts.size(); ++b) { meters.harsh[b] = m.harshCuts[b]; meters.harshLvl[b] = m.harshLvl[b]; }
}

//==============================================================================
// Factory-Presets – nur abweichende Werte, alles andere = Standard
const std::vector<KMVocalPushProcessor::Preset>& KMVocalPushProcessor::factoryPresets()
{
    using namespace pid;
    static const std::vector<Preset> presets {
        { "Default", "INIT", {} },

        // --- MALE
        { "Male Rock Lead", "MALE",    { { push, 72 }, { gain, 2 }, { tone, 35 }, { body, 25 }, { lift, 35 }, { tame, 30 }, { deess, 35 }, { deharsh, 35 },
                                         { satType, 1 }, { satAmt, 15 }, { revOn, 1 }, { revType, 1 }, { revMix, 12 }, { revDuck, 60 } } },
        { "Male Pop Upfront", "MALE",  { { push, 62 }, { tone, 50 }, { body, 10 }, { lift, 45 }, { tame, 40 }, { deess, 40 }, { deharsh, 40 }, { satType, 0 }, { satAmt, 25 },
                                         { dlyOn, 1 }, { dlyType, 2 }, { dlyDiv, 6 }, { dlyFb, 20 }, { dlyMix, 15 }, { dlyDuck, 70 }, { dlyWidth, 80 },
                                         { revOn, 1 }, { revType, 1 }, { revMix, 15 }, { revDuck, 50 } } },
        { "Male Warm Ballad", "MALE",  { { push, 45 }, { tone, -40 }, { body, 35 }, { lift, 30 }, { deess, 25 }, { deharsh, 20 }, { satType, 2 }, { satAmt, 10 },
                                         { revOn, 1 }, { revType, 0 }, { revSize, 60 }, { revMix, 22 }, { revDuck, 40 } } },
        { "Male Pop Warm Octave", "MALE", { { push, 65 }, { tone, 45 }, { body, -20 }, { lift, 40 }, { tame, 35 }, { deess, 40 }, { deharsh, 40 }, { cOctave, 45 },
                                            { revOn, 1 }, { revType, 1 }, { revMix, 14 }, { revDuck, 55 } } },

        // --- FEMALE
        { "Female Pop Air", "FEMALE",  { { push, 62 }, { tone, 80 }, { body, -15 }, { lift, 45 }, { tame, 40 }, { deess, 55 }, { deharsh, 50 }, { width, 15 },
                                         { satType, 0 }, { satAmt, 20 },
                                         { dlyOn, 1 }, { dlyType, 1 }, { dlyDiv, 6 }, { dlyFb, 25 }, { dlyMix, 14 }, { dlyDuck, 70 },
                                         { revOn, 1 }, { revType, 1 }, { revMix, 18 }, { revDuck, 55 } } },
        { "Female Rock Belt", "FEMALE", { { push, 78 }, { gain, 2 }, { tone, 30 }, { body, -10 }, { tame, 45 }, { deess, 50 }, { deharsh, 60 },
                                          { satType, 1 }, { satAmt, 12 }, { revOn, 1 }, { revType, 3 }, { revMix, 12 }, { revDuck, 60 } } },
        { "Female Soft Intimate", "FEMALE", { { push, 40 }, { tone, -25 }, { body, 15 }, { lift, 50 }, { deess, 45 }, { deharsh, 35 }, { mix, 70 },
                                              { revOn, 1 }, { revType, 2 }, { revSize, 40 }, { revMix, 15 }, { revDuck, 30 } } },

        // --- METAL / HEAVY
        { "Metal Scream - Slam It", "METAL", { { push, 100 }, { gain, 3 }, { tone, 20 }, { body, 35 }, { tame, 50 }, { deharsh, 70 }, { deess, 20 }, { dereverb, 30 },
                                               { satType, 4 }, { satAmt, 25 }, { revOn, 1 }, { revType, 0 }, { revMix, 10 }, { revDuck, 80 } } },
        { "Metalcore Clean Chorus Huge", "METAL", { { push, 88 }, { gain, 2 }, { tone, 55 }, { body, 15 }, { lift, 50 }, { tame, 45 }, { deess, 45 }, { deharsh, 60 }, { width, 30 },
                                                    { cOctave, 30 }, { cStadium, 20 },
                                                    { dlyOn, 1 }, { dlyType, 2 }, { dlyDiv, 3 }, { dlyFb, 25 }, { dlyMix, 12 }, { dlyDuck, 80 }, { dlyWidth, 90 },
                                                    { revOn, 1 }, { revType, 0 }, { revSize, 65 }, { revMix, 18 }, { revDuck, 70 } } },
        { "Core Gang Shouts", "METAL", { { push, 95 }, { tone, 10 }, { body, 30 }, { satType, 4 }, { satAmt, 35 }, { width, 70 }, { deharsh, 50 }, { cStadium, 40 },
                                         { revOn, 1 }, { revType, 3 }, { revMix, 20 }, { revDuck, 30 } } },
        { "Old Radio Intro", "METAL", { { push, 75 }, { lofiOn, 1 }, { lofiType, 1 }, { lofiAmt, 65 } } },
        { "Distant Void Bridge", "METAL", { { push, 70 }, { lofiOn, 1 }, { lofiType, 2 }, { lofiAmt, 70 }, { cRevDelay, 40 }, { cRevDiv, 1 } } },
        { "Comms Breakdown Callout", "METAL", { { push, 90 }, { lofiOn, 1 }, { lofiType, 3 }, { lofiAmt, 70 }, { tame, 40 } } },

        // --- RAP / URBAN
        { "Rap Upfront Dry", "RAP", { { push, 80 }, { gain, 2 }, { tone, 40 }, { body, 30 }, { lift, 50 }, { tame, 50 }, { deess, 45 }, { deharsh, 35 }, { dereverb, 40 } } },
        { "Trap Adlibs", "RAP",     { { push, 85 }, { tone, 60 }, { width, 50 }, { lofiOn, 1 }, { lofiType, 1 }, { lofiAmt, 30 },
                                      { dlyOn, 1 }, { dlyType, 1 }, { dlyDiv, 8 }, { dlyFb, 30 }, { dlyMix, 25 }, { dlyDuck, 60 }, { dlyWidth, 100 } } },

        // --- CREATIVE
        { "Arena Chant Chorus", "CREATIVE",  { { push, 80 }, { tone, 40 }, { deharsh, 40 }, { cStadium, 55 }, { revOn, 1 }, { revType, 0 }, { revMix, 15 }, { revDuck, 60 } } },
        { "Kids Choir Bridge", "CREATIVE",   { { push, 65 }, { tone, 30 }, { deess, 40 }, { cChoir, 50 }, { revOn, 1 }, { revType, 4 }, { revMix, 18 }, { revDuck, 50 } } },
        { "Reverse Hall Hook", "CREATIVE", { { push, 60 }, { cRevDelay, 55 }, { cRevDiv, 2 }, { revOn, 1 }, { revType, 0 }, { revMix, 15 } } },
        { "Ghost Teaser Intro", "CREATIVE", { { push, 65 }, { cRevDelay, 60 }, { cRevDiv, 0 } } },
        { "Monster Gang Breakdown", "METAL", { { push, 95 }, { tame, 40 }, { deharsh, 50 }, { cMonster, 60 }, { cOctave, 25 }, { cOctMode, 0 }, { satType, 4 }, { satAmt, 20 } } },
        { "Growl Shouts", "METAL", { { push, 90 }, { deharsh, 55 }, { cOctave, 50 }, { cOctMode, 0 }, { cDouble, 25 } } },
        { "Gate Stutter Hook", "CREATIVE", { { push, 75 }, { cGate, 45 }, { cGateDiv, 2 } } },
        { "Falling Stars", "CREATIVE", { { push, 70 }, { cGlide, 55 }, { cGlideLen, 6 }, { cGlideDepth, 12 }, { cGlideStart, 20 }, { cGlideTempo, 70 } } },
        { "Pitchdown Dub Ending", "CREATIVE", { { push, 70 }, { cPitchOn, 0 }, { cPitchMode, 1 }, { cPitchTime, 4 }, { cPitchDepth, 7 }, { cDouble, 20 } } },
        { "Real Double Lead", "CREATIVE", { { push, 70 }, { tone, 35 }, { cDouble, 55 }, { deess, 40 } } },
        { "Kinderchor Ballad", "CREATIVE", { { push, 50 }, { tone, -20 }, { cChoir, 35 }, { cChoirNote, 21 }, { revOn, 1 }, { revType, 0 }, { revSize, 70 }, { revMix, 22 }, { revDuck, 50 } } },
        { "Vinyl Memory Pop", "CREATIVE",     { { push, 60 }, { tone, 60 }, { deess, 45 }, { cVinyl, 40 }, { satType, 0 }, { satAmt, 20 } } },
        { "Dub Delay Throw", "CREATIVE",     { { push, 65 }, { dlyOn, 1 }, { dlyType, 3 }, { dlyDiv, 4 }, { dlyFb, 70 }, { dlyMix, 35 }, { dlyDuck, 85 }, { dlyWidth, 70 },
                                               { revOn, 1 }, { revType, 1 }, { revMix, 12 } } },
        { "Telephone Bridge", "CREATIVE",    { { push, 75 }, { lofiOn, 1 }, { lofiType, 0 }, { lofiAmt, 70 }, { revOn, 1 }, { revType, 2 }, { revMix, 10 } } },

        // --- UTILITY
        { "Parallel Glue", "UTILITY",       { { push, 85 }, { mix, 40 }, { gain, 3 } } },
        { "Backing Vocals Tucked", "UTILITY", { { push, 75 }, { tone, -20 }, { deess, 60 }, { deharsh, 45 }, { width, 40 }, { body, -25 } } },
        { "Podcast / Voiceover", "UTILITY", { { push, 65 }, { tone, 15 }, { body, 25 }, { lift, 50 }, { tame, 50 }, { deess, 40 }, { deharsh, 30 }, { dereverb, 45 } } },
        { "Roomy Recording Fix", "UTILITY", { { push, 55 }, { dereverb, 70 }, { body, -30 }, { deharsh, 30 } } },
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
    for (auto* param : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (param))
            if (! rp->getParameterID().startsWith ("dontPush"))          // das Gadget bleibt, wie es ist
                rp->setValueNotifyingHost (rp->getDefaultValue());
    bool usesCreative = false;
    for (const auto& [id, value] : factoryPresets()[(size_t) index].values)
    {
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
        if (id.length() > 1 && id[0] == 'c' && CharacterFunctions::isUpperCase (id[1]) && value > 0.0f) usesCreative = true;
    }
    // CREATIVE ist beim Öffnen aus – Presets mit Creative-Effekten schalten es ein
    if (usesCreative) if (auto* rp = apvts.getParameter (pid::creativeOn)) rp->setValueNotifyingHost (1.0f);
}

//==============================================================================
File KMVocalPushProcessor::userPresetFolder()
{
    auto base = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("KieseMusic");
    auto dir = base.getChildFile ("Vocal Mix Designer Presets");
    auto old = base.getChildFile ("Vocal Push Presets");          // alter Name: Vorlagen einmalig mitnehmen
    if (! dir.isDirectory() && old.isDirectory()) old.moveFileTo (dir);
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
            const bool dark = isDarkMode();
            // ältere Projekte kennen die ON-Schalter der Creative-Effekte noch nicht: Effekte mit Pegel > 0 einschalten
            apvts.replaceState (ValueTree::fromXml (*xml));
            migrateState (*xml);
            // Delta-Abhören ist nur zur Kontrolle: nach dem Laden immer aus
            for (auto* id : { &pid::dDeess, &pid::dBreath, &pid::dDereverb, &pid::dDepop, &pid::dDenoise })
                if (auto* prm = apvts.getParameter (*id)) prm->setValueNotifyingHost (0.0f);
            scanHarmonyFolder();   // gespeicherte Stimmen-Plätze übernehmen
            setDarkMode (dark);                      // Darstellung bleibt wie gewählt
            return true;
        }
    return false;
}

// "85dfc4fc-female1" / "female1 (1)" / "Female_1" -> "female1"
String KMVocalPushProcessor::cleanVoiceName (const String& raw)
{
    String n = raw.trim();
    const int dash = n.indexOfChar ('-');
    if (dash >= 6 && n.substring (0, dash).containsOnly ("0123456789abcdefABCDEF")) n = n.substring (dash + 1);
    if (n.endsWithChar (')') && n.lastIndexOf (" (") > 0) n = n.substring (0, n.lastIndexOf (" ("));
    return n.trim();
}

bool KMVocalPushProcessor::isFemaleVoiceName (const String& n)
{
    const auto lo = n.toLowerCase();
    return lo.contains ("female") || lo.startsWith ("frau") || lo.startsWith ("w") || lo.contains ("saengerin") || lo.contains (String::fromUTF8 ("sängerin"));
}

// alle .onnx bis 2 Ebenen tief (z. B. Stimmen/female1/female1.onnx aus dem Colab-Ordner)
static void collectOnnx (const File& dir, int depth, Array<File>& out)
{
    if (! dir.isDirectory() || out.size() > 200) return;
    for (const auto& e : RangedDirectoryIterator (dir, false, "*", File::findFilesAndDirectories | File::ignoreHiddenFiles))
    {
        const auto f = e.getFile();
        if (e.isDirectory()) { if (depth > 0) collectOnnx (f, depth - 1, out); }
        else if (f.hasFileExtension ("onnx")) out.add (f);
    }
}

static bool folderHasContent (const File& dir)
{
    Array<File> fs; collectOnnx (dir, 2, fs);
    for (auto& f : fs) if (f.getFileNameWithoutExtension().containsIgnoreCase ("contentvec")) return true;
    return false;
}

Array<File> KMVocalPushProcessor::harmonyFolderCandidates()
{
    const auto home = File::getSpecialLocation (File::userHomeDirectory);
    Array<File> c;
    for (auto base : { File::getSpecialLocation (File::userDocumentsDirectory), home.getChildFile ("Documents"), home.getChildFile ("Dokumente"),
                       home.getChildFile ("OneDrive/Dokumente"), home.getChildFile ("OneDrive/Documents"),
                       File::getSpecialLocation (File::userDesktopDirectory), home.getChildFile ("OneDrive/Desktop"), home.getChildFile ("Downloads") })
    {
        c.addIfNotAlreadyThere (base.getChildFile ("KieseMusic Stimmen"));
        c.addIfNotAlreadyThere (base.getChildFile ("KieseMusic_Stimmen"));
    }
    c.addIfNotAlreadyThere (home.getChildFile ("Downloads"));   // falls die Dateien einfach im Download-Ordner liegen
    return c;
}

#if JucePlugin_Enable_ARA
kmara::Document* KMVocalPushProcessor::araDocument() const
{
    ARA::PlugIn::DocumentController* dc = nullptr;
    if (auto* pr = getPlaybackRenderer()) dc = pr->getDocumentController();
    else if (auto* er = getEditorRenderer()) dc = er->getDocumentController();
    else if (auto* ev = getEditorView()) dc = ev->getDocumentController();
    return dc != nullptr ? juce::ARADocumentControllerSpecialisation::getSpecialisedDocumentController<kmara::Document> (dc) : nullptr;
}
#endif

void KMVocalPushProcessor::updateAra()
{
    // Akkord-Folge vom Chord Detector (Datei) – höchstens 2x pro Sekunde nachsehen
    {   // auch ohne ARA: HARMONIC FX nutzt die Akkorde ebenfalls
        const auto now = Time::getMillisecondCounter();
        if (now - chordPollMs > 500)
        {
            chordPollMs = now;
            const auto lf = kmchord::linkFile();
            const auto mt = lf.existsAsFile() ? lf.getLastModificationTime().toMilliseconds() : 0;
            if (mt != chordFileTime)
            {
                chordFileTime = mt;
                kmchord::Timeline t;
                if (mt != 0 && kmchord::read (t)) chordTl = std::make_shared<const kmchord::Timeline> (std::move (t));
                else chordTl.reset();
                std::atomic_store (&chordTlAudio, chordTl);
            }
        }
    }
   #if JucePlugin_Enable_ARA
    if (++araLogTick % 25 == 1)
    {
        int nr = -1, ne = -1;
        if (auto* pr = getPlaybackRenderer()) nr = (int) pr->getPlaybackRegions().size();
        if (auto* er = getEditorRenderer()) ne = (int) er->getPlaybackRegions().size();
        kmara::log ("Instanz " + String::toHexString ((pointer_sized_int) this) + ": " + araRoles()
                    + " · Regionen Wiedergabe " + String (nr) + " / Vorhör " + String (ne)
                    + " · ARA-Blöcke " + String (araBlocks.load()) + " · Editor offen: " + (getActiveEditor() != nullptr ? "ja" : "nein"));
    }
    auto* doc = araDocument();
    auto* r = getPlaybackRenderer<kmara::Renderer>();
    if (doc == nullptr || (r != nullptr && ! isEditorView()))
    {
        // nicht gebunden – oder reine Wiedergabe-Instanz (die Einstellungen kommen von der sichtbaren Instanz)
        if (doc != nullptr) doc->removeRequest (this);
        if (doc == nullptr) for (auto& h : araHash) h = 0;
        const ScopedLock sl (araLock);
        araStatus = kmara::Status();
        return;
    }
    kmara::Request req;
    const int em = engineMode ((int) get (pid::hMode));
    const bool harmOn = get (pid::harmonyOn) > 0.5f;
    const bool beatViaAra = em == km::harmony::modeBeat && chordTl != nullptr && ! chordTl->empty();
    araBeatReady = beatViaAra;
    if (harmOn) araHarmEverOn = true;
    const bool modeOk = em == km::harmony::modeKey || em == km::harmony::modeLead || beatViaAra;
    req.mode = em;
    if (beatViaAra) { req.chords = chordTl; req.chordHash = chordTl->contentHash(); }
    req.keyTonic = keyTonic ((int) get (pid::hKeyNote), (int) get (pid::hKeyAcc)); req.keyMinor = get (pid::hKeyMinor) > 0.5f;
    req.feeling = get (pid::hFeeling) / 100.0f;
    {
        const ScopedLock sl (harmonyLock);
        req.contentFile = contentFile;
        for (int i = 0; i < km::harmony::kSlots; ++i)
        {
            auto& j = req.slot[(size_t) i];
            const String nm = i < slotNames.size() ? slotNames[i] : String();
            // berechnet wird jede eingeschaltete Stimme – auch wenn HARMONY gerade aus ist (dann geht es beim Einschalten sofort weiter)
            const int ps = paramSlot (i);
            j.on = modeOk && araHarmEverOn && nm.isNotEmpty() && slotOnParam (i) && i < (int) slotFiles.size() && slotFiles[(size_t) i].existsAsFile();
            j.name = nm;
            if (i < (int) slotFiles.size()) j.voiceFile = slotFiles[(size_t) i];
            j.octave = (int) get (pid::hOct (ps)) - 1; j.interval = (int) get (pid::hInt (ps)); j.noteMask = (int) get (pid::hMask (ps));
        }
    }
    req.computeHashes();
    {
        // Neuberechnung erst, wenn die Einstellungen 0,8 s ruhen (z. B. FEELING-Fader losgelassen)
        const double now = Time::getMillisecondCounterHiRes() * 0.001;
        std::array<uint64_t, km::harmony::kSlots> h {};
        for (int i = 0; i < km::harmony::kSlots; ++i) h[(size_t) i] = req.slot[(size_t) i].hash;
        if (h != araPendingHash) { araPendingHash = h; araPendingSince = now; }
        const bool onlyOnOff = [&] { for (int i = 0; i < km::harmony::kSlots; ++i) if (h[(size_t) i] != 0 && araSentHash[(size_t) i] != 0 && h[(size_t) i] != araSentHash[(size_t) i]) return false; return true; }();
        if (h != araSentHash && (onlyOnOff || now - araPendingSince > 0.8))
        {
            araSentHash = h;
        }
        for (int i = 0; i < km::harmony::kSlots; ++i)
        {
            req.slot[(size_t) i].hash = araSentHash[(size_t) i];
            req.slot[(size_t) i].on = req.slot[(size_t) i].on && araSentHash[(size_t) i] != 0;
            req.keep[(size_t) i] = araFallback[(size_t) i].load();
            araHash[(size_t) i] = araSentHash[(size_t) i];
        }
    }

    std::vector<juce::ARAPlaybackRegion*> regions;
    if (r != nullptr) regions.assign (r->getPlaybackRegions().begin(), r->getPlaybackRegions().end());
    else regions = doc->allRegions();
    std::vector<std::shared_ptr<kmara::SourceData>> sources;
    for (auto* reg : regions)
        if (auto* src = reg->getAudioModification()->getAudioSource<kmara::AudioSource>())
            if (std::find (sources.begin(), sources.end(), src->data) == sources.end())
            {
                sources.push_back (src->data);
                src->data->songOffset = reg->getStartInPlaybackTime() - reg->getStartInAudioModificationTime();
            }
    doc->setRequest (this, req, sources);
    const double phs = r != nullptr ? r->playheadSeconds.load() : araPlayhead.load();
    auto st = doc->makeStatus (req, regions, phs, r != nullptr ? r->playing.load() : phs >= 0.0);
    for (int i = 0; i < km::harmony::kSlots; ++i)
        if (req.slot[(size_t) i].on && st.slotDone[(size_t) i] >= 0.999f)
        {   // neue Version komplett fertig -> merken, alte freigeben
            araGoodHash[(size_t) i] = req.slot[(size_t) i].hash;
            araFallback[(size_t) i] = 0;
        }
    if (araPendingHash != araSentHash) { st.detail = kmlang::tr ("Setting changed – re-rendering starts as soon as you release the control.", "Einstellung geändert – Neuberechnung startet, sobald der Regler losgelassen ist."); }
    if (! harmOn)
    {
        st.phase = kmara::Status::noVoices;
        st.activity = kmlang::tr ("HARMONY is switched off", "HARMONIE ist ausgeschaltet");
        st.detail = kmlang::tr ("Switch on the HARMONY button at the top.", "Oben den HARMONIE-Schalter einschalten.");
    }
    else if (! modeOk && em == km::harmony::modeBeat)
    {
        st.phase = kmara::Status::notAvailable;
        st.activity = kmlang::tr ("CHORD DETECTOR: plugin missing", "CHORD DETECTOR: Plugin fehlt");
        st.detail = kmlang::tr ("Put \"Chord Detector\" as an ARA effect on the chord track – then rendering happens here in the background.", "\"Chord Detector\" als ARA-Effekt auf die Akkord-Spur legen – dann wird hier im Hintergrund berechnet.");
    }
    else if (! modeOk)
    {
        st.phase = kmara::Status::notAvailable;
        st.activity = kmlang::tr ("MIDI runs live (not in the background)", "MIDI läuft live (nicht im Hintergrund)");
        st.detail = kmlang::tr ("KEY and CHORD DETECTOR are rendered in the background. MIDI needs the live signal.", "Im Hintergrund berechnet werden TONART und CHORD DETECTOR. MIDI braucht das Live-Signal.");
    }
    if (beatViaAra)
    {   // AKKORD-Anzeige: Akkord an der Abspielposition
        const int c = phs >= 0.0 ? chordTl->at (phs) : -1;
        harmony.status.chordRoot = c >= 0 ? c / 2 : -1; harmony.status.chordMinor = c >= 0 && (c & 1) != 0;
        harmony.status.mode = km::harmony::modeBeat;
        if (chordTl->state == 1 && st.detail.isEmpty()) st.detail = kmlang::tr ("Chord Detector is still analysing …", "Chord Detector analysiert noch …");
    }
    const ScopedLock sl (araLock);
    araStatus = st;
   #endif
}

void KMVocalPushProcessor::harmonyLog (const String& line)
{
    // kleine Protokolldatei im Stimmen-Ordner (hilft bei der Fehlersuche)
    File dir; { const ScopedLock sl (harmonyLock); dir = harmonyDir; }
    if (! dir.isDirectory()) return;
    auto f = dir.getChildFile ("KieseMusic_Harmony_Protokoll.txt");
    if (f.getSize() > 200000) f.deleteFile();
    f.appendText (Time::getCurrentTime().toString (true, true) + "  " + line + "\r\n");
}

void KMVocalPushProcessor::rescanHarmony()
{
    File dir; { const ScopedLock sl (harmonyLock); dir = harmonyDir; }
    if (! dir.isDirectory() || ! folderHasContent (dir))
    {
        // 1. der zuletzt gewählte Ordner, 2. die üblichen Orte
        const auto mem = rememberedHarmonyFolder();
        if (mem.isDirectory() && folderHasContent (mem)) { setHarmonyFolder (mem, false); return; }
        for (auto& c : harmonyFolderCandidates())
            if (folderHasContent (c)) { setHarmonyFolder (c, true); return; }
    }
    scanHarmonyFolder();
}

void KMVocalPushProcessor::scanHarmonyFolder()
{
    // feste Plätze: Frauenstimmen oben (0..4), Männerstimmen unten (5..9)
    File dir; { const ScopedLock sl (harmonyLock); dir = harmonyDir; }
    Array<File> files; collectOnnx (dir, 2, files);
    File cv;
    StringArray fem, mal; std::map<String, File> byName;
    for (auto& f : files)
    {
        const auto n = cleanVoiceName (f.getFileNameWithoutExtension());
        if (n.containsIgnoreCase ("contentvec")) { if (! cv.existsAsFile()) cv = f; continue; }
        if (n.isEmpty() || byName.count (n.toLowerCase())) continue;
        byName[n.toLowerCase()] = f;
        (isFemaleVoiceName (n) ? fem : mal).add (n);
    }
    // Gangshout-Modelle (aus einem früheren Test) werden ignoriert
    for (auto* grp : { &fem, &mal })
        for (int i = grp->size(); --i >= 0;)
            if (voiceKey ((*grp)[i]).contains ("gangshout")) { byName.erase ((*grp)[i].toLowerCase()); grp->remove (i); }
    // POP CHOIR: Chor-Aufnahme (FLAC/WAV mit "Pop Choir" im Namen) im Stimmen-Ordner
    File choirF;
    if (dir.isDirectory())
        for (const auto& e : RangedDirectoryIterator (dir, true, "*", File::findFiles | File::ignoreHiddenFiles))
        {
            const auto f = e.getFile();
            if ((f.hasFileExtension ("flac") || f.hasFileExtension ("wav")) && voiceKey (f.getFileNameWithoutExtension()).contains ("popchoir")) { choirF = f; break; }
        }
    const String choirName = "female Pop Choir";
    if (choirF.existsAsFile()) { byName[choirName.toLowerCase()] = choirF; fem.add (choirName); }
    // Reihenfolge: nummerierte Stimmen zuerst (Female 1, 2, 3 …), danach benannte (z. B. Female Child) alphabetisch
    auto voiceOrder = [] (StringArray& a)
    {
        std::vector<String> v (a.begin(), a.end());
        auto num = [] (const String& s) { int i = s.length(); while (i > 0 && CharacterFunctions::isDigit (s[i - 1])) --i; return i < s.length() ? s.substring (i).getIntValue() : -1; };
        std::stable_sort (v.begin(), v.end(), [&] (const String& x, const String& y)
        {
            const int nx = num (x), ny = num (y);
            if ((nx >= 0) != (ny >= 0)) return nx >= 0;
            if (nx >= 0 && nx != ny) return nx < ny;
            return x.compareNatural (y) < 0;
        });
        a.clearQuick(); for (auto& s : v) a.add (s);
    };
    voiceOrder (fem); voiceOrder (mal);
    // Feste Reihen: oben (Plätze 0..4) alle Frauenstimmen, unten (5..9) alle Männerstimmen.
    // Bisherige Zuordnung bleibt, solange die Stimme in der richtigen Reihe sitzt (Einstellungen gültig).
    StringArray all; std::vector<File> filesBySlot ((size_t) km::harmony::kSlots);
    for (int i = 0; i < km::harmony::kSlots; ++i) all.add ({});
    static constexpr int kVis = km::harmony::kVisible;
    static constexpr int half = kVis / 2;
    // pro Reihe: Plätze 1–4 für die normalen (nummerierten) Stimmen, die letzten 4 für Sonderstimmen (Mädchen, Kiese, Stadion …)
    static constexpr int kSpecialFrom = half - 4;
    auto isSpecial = [] (const String& n) { return n.isNotEmpty() && ! CharacterFunctions::isDigit (n.getLastCharacter()); };
    auto rowOk = [&] (int slot, bool fem, const String& n)
    {
        if (fem ? slot >= half : slot < half) return false;
        return isSpecial (n) == (slot % half >= kSpecialFrom);
    };
    StringArray prev = StringArray::fromTokens (apvts.state.getProperty ("harmonySlots", String()).toString(), "|", "");
    for (int i = 0; i < jmin (prev.size(), kVis); ++i)
        if (prev[i].isNotEmpty() && byName.count (prev[i].toLowerCase()) && rowOk (i, isFemaleVoiceName (prev[i]), prev[i])) all.set (i, prev[i]);
    auto place = [&] (const StringArray& names, int from, int to)
    {
        for (auto& n : names)
        {
            if (all.contains (n)) continue;
            for (int i = from; i < to; ++i) if (all[i].isEmpty()) { all.set (i, n); break; }
        }
    };
    auto split = [&] (const StringArray& names, bool special) { StringArray r; for (auto& n : names) if (isSpecial (n) == special) r.add (n); return r; };
    place (split (fem, false), 0, kSpecialFrom); place (split (fem, true), kSpecialFrom, half);
    place (split (mal, false), half, half + kSpecialFrom); place (split (mal, true), half + kSpecialFrom, kVis);
    place (fem, 0, half); place (mal, half, kVis);     // falls eine Gruppe mehr Stimmen hat als Plätze
    const int cs = choirF.existsAsFile() ? all.indexOf (choirName) : -1;
    uint32_t fm = 0;
    for (int i = 0; i < kVis; ++i)
        if (all[i].isNotEmpty()) { filesBySlot[(size_t) i] = byName[all[i].toLowerCase()]; if (isFemaleVoiceName (all[i])) fm |= 1u << i; }
    if (cs >= 0) filesBySlot[(size_t) cs] = File();          // keine KI-Stimme: spielt der POP CHOIR
    for (int i = 0; i < km::harmony::kSlots; ++i)
        slotKindA[(size_t) i] = km::harmony::voiceKind (all[i].toLowerCase().toStdString());
    choirSlotA = cs;
    if (choirF.existsAsFile() && choirF != choirBankFile) loadChoirBank (choirF);
    femaleMask = fm;
    for (int i = 0; i < km::harmony::kSlots; ++i)
        slotWide[(size_t) i] = all[i].containsIgnoreCase ("stadium") || all[i].containsIgnoreCase ("stadion") || all[i].containsIgnoreCase ("choir") || all[i].containsIgnoreCase ("chor");
    if (dir.isDirectory() && (fem.size() + mal.size()) > 0) { StringArray vis; for (int i = 0; i < kVis; ++i) vis.add (all[i]); apvts.state.setProperty ("harmonySlots", vis.joinIntoString ("|"), nullptr); }
    uint32_t m = 0; for (int i = 0; i < all.size(); ++i) if (all[i].isNotEmpty() && i != cs) m |= 1u << i;
    const ScopedLock sl (harmonyLock);
    slotNames = all; slotFiles = filesBySlot; contentFile = cv;
    slotMask = m;
    if (! dir.isDirectory()) harmonyErr = kmlang::tr ("No voices folder found – please click \"VOICES FOLDER\" on the left", "Kein Stimmen-Ordner gefunden – bitte links auf \"STIMMEN-ORDNER\" klicken");
    else if (fem.isEmpty() && mal.isEmpty()) harmonyErr = kmlang::tr ("There are no voices in the folder (.onnx files like female1.onnx)", "Im Ordner liegen keine Stimmen (.onnx-Dateien wie female1.onnx)");
    else if (! cv.existsAsFile()) harmonyErr = kmlang::tr ("contentvec.onnx is missing in the folder", "contentvec.onnx fehlt im Ordner");
    else if (harmonyErrFromScan) harmonyErr.clear();
    harmonyErrFromScan = ! dir.isDirectory() || (fem.isEmpty() && mal.isEmpty()) || ! cv.existsAsFile();
}

// Ein/Aus und Panorama einer Engine-Stimme
bool KMVocalPushProcessor::slotOnParam (int i)
{
    if (i == choirSlotA.load() || i < 0 || i >= km::harmony::kVisible) return false;
    return get (pid::hOn (i)) > 0.5f;
}
float KMVocalPushProcessor::slotPanParam (int i)
{
    return get (pid::hPan (paramSlot (i)));
}
// POP CHOIR-Samples im Hintergrund laden: ein Ton pro Halbton (F2..C5)
void KMVocalPushProcessor::loadChoirBank (const File& f)
{
    if (choirLoading.load()) return;
    if (choirLoader.joinable()) choirLoader.join();
    choirBankFile = f; choirLoading = true;
    choirLoader = std::thread ([this, f]
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
        if (rd != nullptr && rd->sampleRate > 8000)
        {
            auto b = std::make_shared<km::choir::Bank>();
            b->sr = rd->sampleRate; b->lo = 41; b->hi = 72;
            const double dur = (double) rd->lengthInSamples / rd->sampleRate;
            const int notes = b->hi - b->lo + 1;
            const double grid = dur > 400.0 ? 20.0 : dur / notes, off = dur > 400.0 ? 0.25 : 0.0;   // Original-Aufnahme oder gepackte Datei
            const int len = (int) (jmin (7.5, grid - off) * rd->sampleRate);
            AudioBuffer<float> tmp (2, len);
            bool ok = len > 1000;
            for (int k = 0; ok && k < notes; ++k)
            {
                tmp.clear();
                ok = rd->read (&tmp, 0, len, (int64) ((k * grid + off) * rd->sampleRate), true, true);
                std::vector<int16_t> L ((size_t) len), R ((size_t) len);
                const int nch = (int) rd->numChannels;
                for (int i = 0; i < len; ++i)
                {
                    const float l = tmp.getSample (0, i), r = nch > 1 ? tmp.getSample (1, i) : l;
                    L[(size_t) i] = (int16_t) jlimit (-32767, 32767, roundToInt (l * 32767.0f));
                    R[(size_t) i] = (int16_t) jlimit (-32767, 32767, roundToInt (r * 32767.0f));
                }
                b->L.push_back (std::move (L)); b->R.push_back (std::move (R));
            }
            if (ok && b->valid()) std::atomic_store (&choirBank, std::shared_ptr<const km::choir::Bank> (b));
        }
        choirLoading = false;
    });
}

// Der gewählte Stimmen-Ordner wird dauerhaft gemerkt (für alle Projekte, nicht nur im Projekt)
static File settingsFile()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("KieseMusic").getChildFile ("VocalPush_Einstellungen.xml");
}
File KMVocalPushProcessor::rememberedHarmonyFolder()
{
    if (auto xml = parseXML (settingsFile()))
        return File (xml->getStringAttribute ("harmonyFolder"));
    return {};
}
static void writeSetting (const String& key, const String& value)
{
    auto f = settingsFile();
    f.getParentDirectory().createDirectory();
    std::unique_ptr<XmlElement> xml (parseXML (f));
    if (xml == nullptr) xml = std::make_unique<XmlElement> ("KieseMusicVocalPush");
    xml->setAttribute (key, value);
    xml->writeTo (f);
}
static void rememberHarmonyFolder (const File& dir) { writeSetting ("harmonyFolder", dir.getFullPathName()); }

float KMVocalPushProcessor::savedFontScale()
{
    if (auto xml = parseXML (settingsFile()))
        return jlimit (kmui::kFontScaleMin, kmui::kFontScaleMax, (float) xml->getDoubleAttribute ("fontScale", 1.0));
    return 1.0f;
}
void KMVocalPushProcessor::saveFontScale (float s) { writeSetting ("fontScale", String (s, 2)); }

// Grafikkarte / CPU: gilt pro Rechner (nicht pro Projekt)
void KMVocalPushProcessor::setHarmonyUseGpu (bool gpu)
{
    if (gpu == kmort::preferGpu()) return;
    kmort::setPreferGpu (gpu);
    writeSetting ("harmonyGpu", gpu ? "1" : "0");
    harmonyLog (gpu ? "Umgeschaltet auf GRAFIKKARTE" : "Umgeschaltet auf CPU");
    harmony.requestReload();
}
bool KMVocalPushProcessor::harmonyUseGpu() const { return kmort::preferGpu(); }

// KI-TEMPO: wie viele Prozessorkerne eine KI-Stimme benutzt – gilt pro Rechner (Studio schonend, Laptop schnell)
void KMVocalPushProcessor::setHarmonySpeed (int level)
{
    level = jlimit (0, 2, level);
    if (level == kmort::cpuPower()) return;
    kmort::setCpuPower (level);
    writeSetting ("harmonySpeed", String (level));
    harmonyLog ("KI-Tempo: " + String (level == 0 ? "SCHONEND" : level == 1 ? "NORMAL" : "SCHNELL"));
    harmony.requestReload();
}
int KMVocalPushProcessor::harmonySpeed() const { return kmort::cpuPower(); }

void KMVocalPushProcessor::setHarmonyFolder (const File& dir, bool remember)
{
    { const ScopedLock sl (harmonyLock); harmonyDir = dir; }
    apvts.state.setProperty ("harmonyFolder", dir.getFullPathName(), nullptr);
    if (remember) rememberHarmonyFolder (dir);
    scanHarmonyFolder();
}

File KMVocalPushProcessor::getHarmonyFolder() const { const ScopedLock sl (harmonyLock); return harmonyDir; }
StringArray KMVocalPushProcessor::harmonySlotNames() const { const ScopedLock sl (harmonyLock); return slotNames; }

void KMVocalPushProcessor::getStateInformation (MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

// ältere Projekte/Presets an neue Versionen anpassen
void KMVocalPushProcessor::migrateState (const XmlElement& xml)
{
    auto setP = [this] (const String& id, float plain) { if (auto* pp = apvts.getParameter (id)) pp->setValueNotifyingHost (pp->convertTo0to1 (plain)); };
    // MANUAL EQ: Band-Modus gab es in v21.4/21.5 noch nicht – Bänder mit dynamischem Bereich werden DYNAMISCH
    if (xml.getChildByAttribute ("id", pid::eqB (0, "Mode")) == nullptr)
        for (int i = 0; i < km::eq::kBands; ++i) if (std::abs (get (pid::eqB (i, "DynR"))) > 0.05f) setP (pid::eqB (i, "Mode"), 1.0f);
    // ON-Schalter der Creative-Effekte gab es früher nicht: Effekte mit Pegel > 0 einschalten
    if (xml.getChildByAttribute ("id", pid::creative[0] + "On") == nullptr)
        for (int i = 0; i < km::cfCount; ++i) setP (pid::creative[i] + "On", get (pid::creative[i]) > 0.0f ? 1.0f : 0.0f);
    // früher 5 Stimmen pro Reihe, jetzt 6: Männer-Plätze 5..9 rücken auf 6..10 (Einstellungen bleiben erhalten)
    // früher Reihenfolge PUSH, OPTO, VELVET – jetzt VELVET, PUSH, OPTO
    if ((int) apvts.state.getProperty ("compOrder", 1) != 2)
    {
        if (xml.getChildByAttribute ("id", pid::compType) != nullptr)
        {
            static const int oldToNew[3] = { 1, 2, 0 };
            setP (pid::compType, (float) oldToNew[jlimit (0, 2, (int) get (pid::compType))]);
        }
        apvts.state.setProperty ("compOrder", 2, nullptr);
    }
    // früher Hall-Typen WARM HALL, CATHEDRAL – jetzt CATHEDRAL, VELVET PLATE, PAD (beide alten -> CATHEDRAL)
    if ((int) apvts.state.getProperty ("revTypeOrder", 1) != 2)
    {
        if (xml.getChildByAttribute ("id", pid::hxRevType) != nullptr) setP (pid::hxRevType, 0.0f);
        apvts.state.setProperty ("revTypeOrder", 2, nullptr);
    }
    int row = (int) apvts.state.getProperty ("slotRow", 5);
    const std::function<String (int)> slotIds[] = { pid::hOn, pid::hLvl, pid::hPan, pid::hOct, pid::hInt, pid::hMidi, pid::hSolo, pid::hMask };
    if (row == 5)
    {
        const std::function<String (int)> ids[] = { pid::hOn, pid::hLvl, pid::hPan, pid::hOct, pid::hInt, pid::hMidi, pid::hSolo, pid::hMask };
        if (xml.getChildByAttribute ("id", pid::hOn (5)) != nullptr)
            for (auto& f : ids)
            {
                for (int i = 9; i >= 5; --i) setP (f (i + 1), get (f (i)));
                if (auto* pp = apvts.getParameter (f (5))) pp->setValueNotifyingHost (pp->getDefaultValue());
            }
        StringArray prev = StringArray::fromTokens (apvts.state.getProperty ("harmonySlots", String()).toString(), "|", "");
        if (prev.size() >= 5) { prev.insert (5, String()); apvts.state.setProperty ("harmonySlots", prev.joinIntoString ("|"), nullptr); }
        apvts.state.setProperty ("slotRow", 6, nullptr); row = 6;
    }
    // 6 -> 7 Stimmen pro Reihe (3 Sonderstimmen): Männer-Plätze 6..11 rücken auf 7..12
    if (row == 6)
    {
        if (xml.getChildByAttribute ("id", pid::hOn (6)) != nullptr)
            for (auto& f : slotIds)
            {
                for (int i = 11; i >= 6; --i) setP (f (i + 1), get (f (i)));
                if (auto* pp = apvts.getParameter (f (6))) pp->setValueNotifyingHost (pp->getDefaultValue());
            }
        StringArray prev = StringArray::fromTokens (apvts.state.getProperty ("harmonySlots", String()).toString(), "|", "");
        if (prev.size() >= 6) { prev.insert (6, String()); apvts.state.setProperty ("harmonySlots", prev.joinIntoString ("|"), nullptr); }
        apvts.state.setProperty ("slotRow", 7, nullptr); row = 7;
    }
    // 7 -> 8 Stimmen pro Reihe (4 Sonderstimmen): Männer-Plätze 7..13 rücken auf 8..14
    if (row == 7)
    {
        if (xml.getChildByAttribute ("id", pid::hOn (7)) != nullptr)
            for (auto& f : slotIds)
            {
                for (int i = 13; i >= 7; --i) setP (f (i + 1), get (f (i)));
                if (auto* pp = apvts.getParameter (f (7))) pp->setValueNotifyingHost (pp->getDefaultValue());
            }
        StringArray prev = StringArray::fromTokens (apvts.state.getProperty ("harmonySlots", String()).toString(), "|", "");
        if (prev.size() >= 7) { prev.insert (7, String()); apvts.state.setProperty ("harmonySlots", prev.joinIntoString ("|"), nullptr); }
        apvts.state.setProperty ("slotRow", 8, nullptr);
    }
}

void KMVocalPushProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (ValueTree::fromXml (*xml));
            migrateState (*xml);
            // Delta-Abhören ist nur zur Kontrolle: nach dem Laden immer aus
            for (auto* id : { &pid::dDeess, &pid::dBreath, &pid::dDereverb, &pid::dDepop, &pid::dDenoise })
                if (auto* prm = apvts.getParameter (*id)) prm->setValueNotifyingHost (0.0f);
            scanHarmonyFolder();   // gespeicherte Stimmen-Plätze übernehmen
            const String hf = apvts.state.getProperty ("harmonyFolder", String()).toString();
            // Ordner aus dem Projekt nur übernehmen, wenn es ihn auf diesem Rechner gibt – sonst bleibt der gemerkte
            if (hf.isNotEmpty() && File (hf) != getHarmonyFolder() && folderHasContent (File (hf))) setHarmonyFolder (File (hf), false);
            else apvts.state.setProperty ("harmonyFolder", getHarmonyFolder().getFullPathName(), nullptr);
        }
}

AudioProcessorEditor* KMVocalPushProcessor::createEditor() { return new KMVocalPushEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KMVocalPushProcessor(); }


//==============================================================================
// HARMONY-Presets
juce::String KMVocalPushProcessor::voiceKey (const juce::String& fileName)
{
    juce::String k;
    for (auto c : fileName.toLowerCase()) if (CharacterFunctions::isLetterOrDigit (c)) k << juce::String::charToString (c);
    return k;
}

const std::vector<KMVocalPushProcessor::HarmonyPreset>& KMVocalPushProcessor::harmonyPresets()
{
    // Intervall: 0 UNISONO, 1 TERZ +, 2 TERZ -, 3 QUINTE +, 4 QUINTE -, 5 OKTAVE +, 6 OKTAVE -   ·   Pan: -100 links … +100 rechts
    static const std::vector<HarmonyPreset> p = {
        // --- aus deinen Screenshots
        { "4 Men Singing Octave Down", false, 27, 100, 33, 42, 100, false,
          { { "male1", 100, -100, 6 }, { "male3", 100, -68, 6 }, { "male4", 100, 68, 6 }, { "male2", 100, 100, 6 } } },
        { "Barbershop", false, 66, 100, 32, 28, 0, false,
          { { "male1", 80, -2, 1 }, { "male2", 73, 100, 2 }, { "male3", 73, -68, 3 }, { "male4", 63, 34, 4 }, { "malekiese", 61, 0, 6 } } },
        { "Children Choir Big", false, 38, 100, 33, 77, 0, false,
          { { "femalechild", 84, 69, 1 }, { "femalechildrenschoir", 100, 0, 0 }, { "malelittleboy", 100, -70, 3 } } },
        { "Everybody Come Together", false, 46, 100, 0, 55, 0, false,
          { { "female1", 71, 13, 0 }, { "female2", 73, -100, 1 }, { "female3", 79, 63, 3 }, { "female4", 62, -36, 5 },
            { "male1", 70, -13, 0 }, { "male2", 73, 100, 2 }, { "male3", 84, -67, 4 }, { "male4", 63, 34, 6 },
            { "malestadium", 72, 6, 0 }, { "malekiese", 61, 0, 6 } } },
        { "Full Stadion", false, 41, 100, 36, 73, 0, false,
          { { "femalechildrenschoir", 100, 0, 0 }, { "male1", 80, -2, 5 }, { "malestadium", 100, 0, 0 } } },
        { "Girlsgroup", false, 38, 100, 0, 73, 0, false,
          { { "female1", 100, 52, 0 }, { "female2", 100, -68, 1 }, { "female3", 96, 36, 3 }, { "female4", 72, -11, 5 } } },
        { "Lonely Boy", false, 57, 100, 33, 36, 0, false,
          { { "malelittleboy", 100, 0, 0 } } },
        { "Talentless Family", false, 38, 100, 89, 61, 37, false,
          { { "female1", 100, 100, 0 }, { "female2", 100, -100, 1 }, { "female3", 100, 75, 3 }, { "female4", 100, -82, 5 }, { "femalechild", 100, 52, 1 },
            { "male1", 100, 32, 1 }, { "male2", 100, -62, 2 }, { "male3", 100, -36, 3 }, { "male4", 100, 15, 4 },
            { "malekiese", 100, -16, 6 }, { "malelittleboy", 100, -2, 2 } } },
        // --- neue Vorschläge zum Testen
        { "Gospel Sunday", true, 45, 100, 40, 45, 30, false,
          { { "female1", 60, 0, 5 }, { "female2", 85, -55, 1 }, { "female3", 85, 55, 3 }, { "male2", 80, -30, 2 }, { "male3", 80, 30, 4 }, { "male4", 70, 0, 6 } } },
        { "Soul Duet", true, 40, 100, 25, 30, 0, false,
          { { "female2", 85, -40, 1 }, { "male1", 80, 40, 2 } } },
        { "Pop Wall Wide", true, 55, 100, 30, 25, 60, false,
          { { "female1", 75, -80, 0 }, { "female4", 75, 80, 0 }, { "female2", 70, -45, 1 }, { "female3", 70, 45, 3 } } },
        { "Angel Choir", true, 40, 100, 35, 90, 0, false,
          { { "femalechildrenschoir", 90, 0, 0 }, { "femalechild", 70, -50, 5 }, { "female3", 70, 50, 3 } } },
        { "Dark Monks", true, 54, 100, 25, 70, 0, false,
          { { "male4", 90, -35, 6 }, { "malestadium", 85, 35, 6 }, { "male2", 70, 0, 4 } } },
        { "Octave Ghost", true, 66, 100, 15, 60, 0, false,
          { { "female3", 68, -20, 5 }, { "male4", 80, 20, 6 } } },
        { "Little Ones", true, 59, 100, 45, 40, 0, true,
          { { "femalechild", 85, -30, 0 }, { "malelittleboy", 85, 30, 0 } } },
        { "Arena Hook", true, 45, 100, 40, 60, 20, false,
          { { "malestadium", 90, 0, 0 }, { "femalechildrenschoir", 75, -40, 0 }, { "male2", 70, 40, 2 } } },
    };
    return p;
}

void KMVocalPushProcessor::applyHarmonyPreset (const HarmonyPreset& hp)
{
    auto setP = [this] (const String& id, float plain) { if (auto* pp = apvts.getParameter (id)) pp->setValueNotifyingHost (pp->convertTo0to1 (plain)); };
    setP (pid::hMaster, hp.master); setP (pid::hFeeling, hp.feeling); setP (pid::hHumanize, hp.humanize);
    setP (pid::hReverbPlus, hp.reverb); setP (pid::hDoubler, hp.doubler); setP (pid::hLeadMute, hp.muteLead ? 1.0f : 0.0f);
    const auto names = harmonySlotNames();
    for (int i = 0; i < km::harmony::kVisible; ++i)
    {
        const String key = voiceKey (i < names.size() ? names[i] : String());
        const HarmonyPresetVoice* v = nullptr;
        if (key.isNotEmpty()) for (auto& pv : hp.voices) if (key == pv.key) { v = &pv; break; }
        setP (pid::hSolo (i), 0.0f);
        if (v != nullptr) { setP (pid::hLvl (i), v->level); setP (pid::hPan (i), v->pan); setP (pid::hInt (i), (float) v->interval); setP (pid::hOn (i), 1.0f); }
        else setP (pid::hOn (i), 0.0f);
    }
    if (auto* pp = apvts.getParameter (pid::harmonyOn)) pp->setValueNotifyingHost (1.0f);
}

juce::File KMVocalPushProcessor::harmonyPresetFolder()
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("KieseMusic").getChildFile ("Harmony Presets");
    dir.createDirectory();
    return dir;
}

bool KMVocalPushProcessor::saveHarmonyPreset (const String& name)
{
    XmlElement x ("KMHarmonyPreset");
    x.setAttribute ("master", get (pid::hMaster)); x.setAttribute ("feeling", get (pid::hFeeling)); x.setAttribute ("humanize", get (pid::hHumanize));
    x.setAttribute ("reverb", get (pid::hReverbPlus)); x.setAttribute ("doubler", get (pid::hDoubler)); x.setAttribute ("muteLead", get (pid::hLeadMute) > 0.5f);
    const auto names = harmonySlotNames();
    for (int i = 0; i < km::harmony::kVisible; ++i)
    {
        if (i >= names.size() || names[i].isEmpty() || get (pid::hOn (i)) < 0.5f) continue;
        auto* v = x.createNewChildElement ("Voice");
        v->setAttribute ("key", voiceKey (names[i])); v->setAttribute ("level", get (pid::hLvl (i)));
        v->setAttribute ("pan", get (pid::hPan (i))); v->setAttribute ("interval", (int) get (pid::hInt (i)));
    }
    return x.writeTo (harmonyPresetFolder().getChildFile (File::createLegalFileName (name.trim())).withFileExtension ("kmharm"));
}

bool KMVocalPushProcessor::loadHarmonyPresetFile (const File& f)
{
    auto x = parseXML (f);
    if (x == nullptr || ! x->hasTagName ("KMHarmonyPreset")) return false;
    std::vector<std::string> keys;                 // hält die Namen, solange das Preset angewendet wird
    for (auto* v : x->getChildWithTagNameIterator ("Voice")) keys.push_back (v->getStringAttribute ("key").toStdString());
    HarmonyPreset hp { f.getFileNameWithoutExtension(), false, (float) x->getDoubleAttribute ("master", 50), (float) x->getDoubleAttribute ("feeling", 100),
                       (float) x->getDoubleAttribute ("humanize", 30), (float) x->getDoubleAttribute ("reverb", 0), (float) x->getDoubleAttribute ("doubler", 0),
                       x->getBoolAttribute ("muteLead", false), {} };
    size_t k = 0;
    for (auto* v : x->getChildWithTagNameIterator ("Voice"))
        hp.voices.push_back ({ keys[k++].c_str(), (float) v->getDoubleAttribute ("level", 75), (float) v->getDoubleAttribute ("pan", 0), v->getIntAttribute ("interval", 0) });
    applyHarmonyPreset (hp);
    return true;
}
