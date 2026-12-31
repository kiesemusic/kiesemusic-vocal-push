#pragma once
#include <JuceHeader.h>
#include "KMOrt.h"
#include "KMAra.h"
#include "dsp/KMVocalChain.h"
#include "dsp/KMPopChoir.h"
#include "dsp/KMDenoise.h"
#include <thread>

// Parameter-IDs
namespace pid
{
    inline const juce::String output = "output", push = "push", compType = "compType", hDoubler = "hDoubler",
        hxDlyExt = "hxDlyExt", hxRevExt = "hxRevExt", hxDlyMix = "hxDlyMix", hxDlyFb = "hxDlyFb", hxDlyDuck = "hxDlyDuck", hxDlyDivL = "hxDlyDivL", hxDlyDivR = "hxDlyDivR",
        hxDlyMode = "hxDlyMode", hxDlyRoleL = "hxDlyRoleL", hxDlyRoleR = "hxDlyRoleR", hxDlyOct = "hxDlyOct", hxDlyOrbit = "hxDlyOrbit", hxDlyOrbitRate = "hxDlyOrbitRate",
        hxRevMix = "hxRevMix", hxRevSize = "hxRevSize", hxRevDuck = "hxRevDuck", hxRevVoicing = "hxRevVoicing", hxRevChar = "hxRevChar", hxRevGlide = "hxRevGlide",
        hxRevFuture = "hxRevFuture", hxRevOrbit = "hxRevOrbit", hxRevOrbitRate = "hxRevOrbitRate", hxRevType = "hxRevType", hxRevTiming = "hxRevTiming", hxRevTail = "hxRevTail",
        hxDlyHp = "hxDlyHp", hxDlyLp = "hxDlyLp", hxRevHp = "hxRevHp", hxRevLp = "hxRevLp", hxRevGlideDiv = "hxRevGlideDiv", hxRevVocal = "hxRevVocal", hxRevSynth = "hxRevSynth",
        hxEqLoF = "hxEqLoF", hxEqLoG = "hxEqLoG", hxEqMiF = "hxEqMiF", hxEqMiG = "hxEqMiG", hxEqHiF = "hxEqHiF", hxEqHiG = "hxEqHiG", gain = "gain", tone = "tone", body = "body", mix = "mix", limiter = "limiter",
        lift = "lift", tame = "tame", deess = "deess", deharsh = "deharsh", dereverb = "dereverb",
        satType = "satType", satAmt = "satAmt", lofiType = "lofiType", lofiAmt = "lofiAmt", width = "width",
        dlyOn = "dlyOn", dlyType = "dlyType", dlyDiv = "dlyDiv", dlyFb = "dlyFb", dlyMix = "dlyMix", dlyDuck = "dlyDuck", dlyWidth = "dlyWidth",
        revOn = "revOn", revType = "revType", revSize = "revSize", revMix = "revMix", revDuck = "revDuck",
        mainOn = "mainOn", pushX = "pushX", bodyX = "bodyX", cleanOn = "cleanOn", colorOn = "colorOn", spaceOn = "spaceOn", satOn = "satOn", lofiOn = "lofiOn", dblOn = "dblOn",
        cOctave = "cOctave", cDouble = "cDouble", cChoir = "cChoir", cStadium = "cStadium", cMonster = "cMonster",
        cVinyl = "cVinyl", cGate = "cGate", cGlide = "cGlide", cRevDelay = "cRevDelay",
        cRevDiv = "cRevDiv", cGateDiv = "cGateDiv",
        cGlideLen = "cGlideLen", cMonsterL = "cMonsterL", cMonsterR = "cMonsterR", cGlideDepth = "cGlideDepth", cGlideStart = "cGlideStart", cGlideTempo = "cGlideTempo",
        cGlideLC = "cGlideLC", cGlideHC = "cGlideHC", cOctLC = "cOctLC", cOctHC = "cOctHC",
        breath = "breath", depop = "depop", denoise = "denoise",
        dDeess = "deltaDeess", dBreath = "deltaBreath", dDereverb = "deltaDereverb", dDepop = "deltaDepop", dDenoise = "deltaDenoise",
        cOctMode = "cOctMode", cChoirNote = "cChoirNote",
        cPitchOn = "cPitchOn", cPitchMode = "cPitchMode", cPitchTime = "cPitchTime", cPitchDepth = "cPitchDepth", cPitchLevel = "cPitchLevel",
        chainOn = "chainOn", creativeOn = "creativeOn", harshLo = "harshLo", harshHi = "harshHi",
        burpOn = "dontPush", burpAmt = "dontPushAmount",
        harmonyOn = "harmonyOn", hfxOn = "hfxOn", hxMuteLead = "hxMuteLead", hLeadMute = "hLeadMute", hMode = "hMode", hKeyNote = "hKeyNote", hKeyAcc = "hKeyAcc", hKeyMinor = "hKeyMinor", hMaster = "hMaster", hFeeling = "hFeeling", hHumanize = "hHumanize", hReverbPlus = "hReverbPlus", hComp = "hComp";
    // pro Stimme (Slot 0..19): an/aus, Pegel, Panorama, Oktave, Intervall (nur Beat-Modus)
    inline juce::String hOn (int i)  { return "hOn"  + juce::String (i); }
    // MANUAL EQ: eqOn, eqAuto, eqOut und pro Band eq<i>On/Type/Freq/Gain/Q/Slope/DynR/DynT
    inline const juce::String eqOn = "eqOn", eqAuto = "eqAuto", eqOut = "eqOut";
    inline juce::String eqB (int i, const char* k) { return "eq" + juce::String (i + 1) + k; }
    inline const juce::String eqResoOn = "eqResoOn", eqResoMode = "eqResoMode", eqResoAmt = "eqResoAmt";
    // MANUAL EQ als Regler-Ansicht (nur Ohren, keine Kurve): eigener kleiner EQ, gilt, solange diese Ansicht gewählt ist
    inline const juce::String eqView = "eqView",
        kLcF = "eqkLcF", kHcF = "eqkHcF", kLoG = "eqkLoG", kLoF = "eqkLoF", kLoBell = "eqkLoBell",
        kM1G = "eqkM1G", kM1F = "eqkM1F", kM1Nar = "eqkM1Nar", kM2G = "eqkM2G", kM2F = "eqkM2F", kM2Nar = "eqkM2Nar",
        kHiG = "eqkHiG", kHiF = "eqkHiF", kHiBell = "eqkHiBell";
    inline juce::String eqRn (int i, const char* k) { return "eqRn" + juce::String (i + 1) + k; }      // gelernte Resonanz: F, G (Tiefe), Q
    inline juce::String hLvl (int i) { return "hLvl" + juce::String (i); }
    inline juce::String hPan (int i) { return "hPan" + juce::String (i); }
    inline juce::String hOct (int i) { return "hOct" + juce::String (i); }
    inline juce::String hInt (int i) { return "hInt" + juce::String (i); }
    inline juce::String hMidi (int i) { return "hMidi" + juce::String (i); }
    inline juce::String hSolo (int i) { return "hSolo" + juce::String (i); }
    inline juce::String hMask (int i) { return "hMask" + juce::String (i); }   // erlaubte Töne der Stimme (Bit 0 = C … Bit 11 = H)
    inline const juce::StringArray creative { cOctave, cDouble, cChoir, cStadium, cMonster, cVinyl, cGate, cGlide, cRevDelay };
}

namespace choices
{
    inline const juce::StringArray sat    { "POP EDGE", "TAPE", "TUBE", "CONSOLE", "CRUNCH" };
    // Parameter-Index -> DSP-Typ
    inline int satTypeToDsp (int idx) { static const int m[5] = { 4, 0, 1, 2, 3 }; return m[juce::jlimit (0, 4, idx)]; }
    inline const juce::StringArray lofi   { "PHONE", "RADIO", "DISTANT VOID", "COMMS" };
    inline const juce::StringArray dly    { "STEREO", "PING-PONG", "WIDE", "DUB", "TAPE", "SLAPBACK" };
    inline const juce::StringArray div    { "1/1", "1/2", "1/2 D", "1/4", "1/4 D", "1/4 T", "1/8", "1/8 D", "1/8 T", "1/16" };
    inline const juce::StringArray rev    { "HALL", "PLATE", "ROOM", "CHAMBER", "CATHEDRAL" };
    inline const juce::StringArray revDiv  { "1 BAR", "1/2", "1/4", "1/8" };
    inline const juce::StringArray gateDiv { "1/4", "1/8", "1/16", "1/32" };
    inline const juce::StringArray octMode { "MONO", "WIDE" };
    inline const juce::StringArray hOctave { "-1", "0", "+1" };
    inline const juce::StringArray hModes { "TONART", "CHORD DETECTOR", "MIDI" };
    inline const juce::StringArray compTypes { "VELVET", "PUSH", "OPTO" };
    inline constexpr int compEngine[3] = { 2, 0, 1 };   // Auswahl -> Kompressor-Typ in der Kette
    inline const juce::StringArray hxDivs { "1/2", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16" };
    inline const juce::StringArray hxModes { "RANDOM", "FEST" };
    inline const juce::StringArray hxRoles { "TERZ +", "TERZ -", "QUINTE +", "QUINTE -", "OKTAVE +", "OKTAVE -", "GRUNDTON" };
    inline const juce::StringArray hxOcts { "1 OKTAVE", "2 OKTAVEN" };
    inline const juce::StringArray hxVoicings { "DREIKLANG", "GROSSER AKKORD" };
    inline const juce::StringArray hxRevTypes { "CATHEDRAL", "VELVET PLATE", "PAD" };
    inline constexpr int hxRevAlgo[3] = { 2, 4, 5 };   // Auswahl -> Hall-Algorithmus
    inline const juce::StringArray hxGlideDivs { "1/16", "1/8", "1/4", "1/2", "1 BAR", "2 BARS" };
    inline constexpr double hxGlideBeats[6] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 };
    inline const juce::StringArray hKeyNotes { "A", "B", "C", "D", "E", "F", "G" };
    inline const juce::StringArray hKeyAccs { "-", "#", "b" };
    inline const juce::StringArray hMidiNote { "MIDI: AUTO", "MIDI: NOTE 1", "MIDI: NOTE 2", "MIDI: NOTE 3", "MIDI: NOTE 4", "MIDI: NOTE 5", "MIDI: NOTE 6" };
    inline const juce::StringArray hInterval { "UNISONO", "TERZ +", "TERZ -", "QUINTE +", "QUINTE -", "OKTAVE +", "OKTAVE -" };
    inline const juce::StringArray pitchMode { "MAIN", "DUB" };
    inline const juce::StringArray pitchTime { "1/16", "1/8", "1/4", "1/2", "1 BAR", "2 BARS" };
    // Kinderchor-Oktavgrenze: C3 ... C6
    inline constexpr int choirFirstMidi = 48;
    inline juce::String noteName (int midi)
    {
        static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (n[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
    }
    inline juce::StringArray choirNotes() { juce::StringArray a; for (int m = choirFirstMidi; m <= 84; ++m) a.add (noteName (m)); return a; }
    inline double midiToHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
}

// Messwerte für die GUI (lock-frei)
struct MeterBus
{
    std::atomic<float> grDown { 0 }, up { 0 }, rider { 0 }, deess { 0 }, dereverb { 0 }, limit { 0 }, sat { 0 }, lofi { 0 },
                       dly { 0 }, dlyDuck { 0 }, rev { 0 }, revDuck { 0 }, inPeak { 0 }, outPeak { 0 }, bpm { 120 };
    std::array<std::atomic<float>, km::cfCount> creative {};
    std::atomic<float> pitch { 0 }, net { 0 }, pitchProgress { 0 };
    std::atomic<bool> choirLow { false };
    std::atomic<float> denoiseDb { 0 }, denoiseBreath { 0 };
    std::atomic<float> burp { 0 }, popDb { 0 }, clickAct { 0 }, breathDb { 0 }, breathK { 0 };
    std::atomic<int>   latencyMs { 0 };
    std::array<std::atomic<float>, km::DeHarsh::kBands> harsh {}, harshLvl {};
};

class KMVocalPushProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
                           #if JucePlugin_Enable_ARA
                            , public juce::AudioProcessorARAExtension
                           #endif
{
    std::atomic<bool> pitchOffPending { false };
public:
    KMVocalPushProcessor();
    ~KMVocalPushProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
   #if JucePlugin_Enable_ARA
    void didBindToARA() noexcept override;
   #endif
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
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

    bool isDarkMode() const { return (bool) apvts.state.getProperty ("darkMode", true); }
    void setDarkMode (bool d) { apvts.state.setProperty ("darkMode", d, nullptr); }

    juce::AudioProcessorValueTreeState apvts;
    MeterBus meters;

    // HARMONY ENGINE
    // Modus-Schalter (Reihenfolge im GUI) -> Engine-Modus
    static int engineMode (int choice) { static const int m[3] = { km::harmony::modeKey, km::harmony::modeBeat, km::harmony::modeMidi }; return m[juce::jlimit (0, 2, choice)]; }
    // gewählte Tonart als Halbton 0..11 (C = 0)
    static int scaleMask (int tonic, bool minor)
    {
        static const int majS[7] = { 0, 2, 4, 5, 7, 9, 11 }, minS[7] = { 0, 2, 3, 5, 7, 8, 10 };
        int m = 0; for (int i = 0; i < 7; ++i) m |= 1 << ((tonic + (minor ? minS[i] : majS[i])) % 12);
        return m;
    }
    // HARMONY LEVEL: Fader-Kennlinie (leise Bereiche fein einstellbar)
    static float masterGain (float x) { return x <= 0.0f ? 0.0f : 1.3f * std::pow (juce::jlimit (0.0f, 1.0f, x), 2.5f); }
    static int keyTonic (int note, int acc) { static const int st[7] = { 9, 11, 0, 2, 4, 5, 7 }; return ((st[juce::jlimit (0, 6, note)] + (acc == 1 ? 1 : acc == 2 ? -1 : 0)) % 12 + 12) % 12; }
    static bool isFemaleVoiceName (const juce::String& n);
    static juce::String cleanVoiceName (const juce::String& raw);
    void migrateState (const juce::XmlElement& xml);
    bool chordDetectorLinked() const { return chordTl != nullptr && ! chordTl->empty(); }   // Message-Thread
    std::shared_ptr<const kmchord::Timeline> chordTimeline() const { return chordTl; }      // Message-Thread
    const km::hfx::Meters& harmonicFxMeters() const { return post.harmonicMeters(); }
    const km::ScopeRing& chainScope() const { return core.scope(); }   // feine Messverläufe für die Grafiken
    const km::ScopeRing& spaceScope() const { return post.scope(); }
    static juce::Array<juce::File> harmonyFolderCandidates();
    void rescanHarmony();
    void setHarmonyUseGpu (bool gpu);
    bool harmonyUseGpu() const;
    void setHarmonySpeed (int level);   // KI-TEMPO 0..2, gilt pro Rechner
    int harmonySpeed() const;
    void harmonyLog (const juce::String& line);                                    // Ordner neu einlesen (sucht auch selbst in Dokumente/Desktop/Downloads)
    km::HarmonyEngine harmony;
    void setHarmonyFolder (const juce::File& dir, bool remember = true);   // Ordner mit contentvec.onnx + Stimmen (wird dauerhaft gemerkt)
    static juce::File rememberedHarmonyFolder();
    static float savedFontScale();                 // Schriftgröße der Oberfläche (pro Rechner)
    static void saveFontScale (float s);
    juce::File getHarmonyFolder() const;
    static juce::File defaultHarmonyFolder() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("KieseMusic Stimmen"); }
    juce::StringArray harmonySlotNames() const;
    // HARMONY-Presets: Stimmen werden über ihren Namen gefunden (z. B. "female1", "male_Kiese"), egal auf welchem Platz sie liegen
    struct HarmonyPresetVoice { const char* key; float level, pan; int interval; };
    struct HarmonyPreset
    {
        juce::String name; bool suggestion;            // suggestion = neue Vorschläge zum Testen
        float master, feeling, humanize, reverb, doubler; bool muteLead;
        std::vector<HarmonyPresetVoice> voices;        // nicht genannte Stimmen = aus
    };
    static const std::vector<HarmonyPreset>& harmonyPresets();
    void applyHarmonyPreset (const HarmonyPreset&);
    static juce::File harmonyPresetFolder();
    bool saveHarmonyPreset (const juce::String& name);
    bool loadHarmonyPresetFile (const juce::File&);
    static juce::String voiceKey (const juce::String& fileName);
    bool slotIsFemale (int i) const { return ((femaleMask.load() >> i) & 1u) != 0; }
    int slotKind (int i) const { return i >= 0 && i < km::harmony::kSlots ? slotKindA[(size_t) i].load() : 0; }
    int choirSlot() const { return choirSlotA.load(); }                  // Platz des POP CHOIR (-1 = keiner)
    bool choirLoaded() const { return std::atomic_load (&choirBank) != nullptr; }              // Name pro Slot ("" = frei)
    juce::String harmonyError() const { const juce::ScopedLock sl (harmonyLock); return harmonyErr; }

    // ARA (Reaper u. a.): Harmonien werden im Hintergrund berechnet
    kmara::Status getAraStatus() const { const juce::ScopedLock sl (araLock); return araStatus; }
    // Vorhör-Ton der Tastatur (neutraler Klang, solange die Taste gedrückt ist), -1 = aus
    std::atomic<int> previewNote { -1 };
    // MANUAL EQ: Band vorhören (Alt + Ziehen im EQ-Fenster), -1 = aus; Fenster offen -> Analyzer füllen
    std::atomic<int> eqSolo { -1 };
    std::vector<std::array<std::atomic<float>*, 9>> eqPtrs;
    std::vector<std::array<std::atomic<float>*, 3>> rnPtrs;     // gelernte Resonanzen
    int coreLatSeen = 0;                                          // nur Audio-Thread      // im Konstruktor gefüllt, danach nur gelesen
    std::atomic<float> eqSoloHz { 1000.0f }, eqSoloQ { 1.0f };
    void setEqView (bool on) { core.eqView = on; }
    const km::SampleRing& eqPreRing() const { return core.eqPre; }
    const km::SampleRing& eqPostRing() const { return core.eqPost; }
    double eqRate() const { return core.chainRate(); }
    const km::eq::LookStage& eqLook() const { return core.manualEq().look; }                        // nur Anzeige (atomare Werte)
    float manualEqDynamicDb (int b) const { return (float) core.manualEq().band (b).dynamicDb(); }   // nur Anzeige
    // gerade gesungener Ton einer Stimme (für die Tastatur), -1 = keiner
    int currentNote (int slot) const
    {
        if (isAraBound() && araHash[(size_t) slot].load() != 0) return araNoteNow[(size_t) slot];
        return harmony.isActive() ? harmony.status.note[(size_t) slot].load() : -1;
    }
    juce::String araRoles() const
    {
       #if JucePlugin_Enable_ARA
        if (! isBoundToARA()) return "nicht gebunden";
        juce::StringArray r;
        if (isPlaybackRenderer()) r.add ("Wiedergabe");
        if (isEditorRenderer()) r.add ("Vorhör");
        if (isEditorView()) r.add ("Ansicht");
        return "gebunden (" + r.joinIntoString (", ") + ")";
       #else
        return "ohne ARA gebaut";
       #endif
    }
    std::atomic<int> araBlocks { 0 };
   #if JucePlugin_Enable_ARA
    kmara::Document* araDocument() const;
   #endif
    bool isAraBound() const
    {
       #if JucePlugin_Enable_ARA
        return isBoundToARA() && ! (isPlaybackRenderer() && ! isEditorView());
       #else
        return false;
       #endif
    }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float get (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    void handleAsyncUpdate() override;
    int totalLatency() const;

    void scanHarmonyFolder();
    void updateAra();                                           // Message-Thread, 5x pro Sekunde
    std::shared_ptr<const kmchord::Timeline> chordTl;           // Akkorde vom Chord Detector (BEAT über ARA)
    std::shared_ptr<const kmchord::Timeline> chordTlAudio;      // dieselben, für den Audio-Thread (atomic_load/store)
    juce::AudioBuffer<float> hfxSc;
    juce::int64 chordFileTime = -1; juce::uint32 chordPollMs = 0;
    std::atomic<bool> araBeatReady { false };
    bool araHarmEverOn = false;                                 // ARA rechnet erst, wenn HARMONY einmal eingeschaltet wurde
    struct AraTimer : juce::Timer { KMVocalPushProcessor& p; explicit AraTimer (KMVocalPushProcessor& x) : p (x) {} void timerCallback() override { p.updateAra(); } };
    std::unique_ptr<AraTimer> araTimer;
    mutable juce::CriticalSection araLock;
    kmara::Status araStatus;
    std::array<std::atomic<uint64_t>, km::harmony::kSlots> araHash {}, araFallback {};
    std::array<km::HumanizeReader, km::harmony::kSlots> araHum {};     // HUMANIZE pro Stimme (nachträglich)
    std::array<float, km::harmony::kSlots> araXf {};                    // Überblendung alte -> neue Berechnung
    std::array<int, km::harmony::kSlots> araNoteNow {};
    // Neuberechnung erst, wenn die Einstellungen kurz ruhen (Fader losgelassen)
    std::array<uint64_t, km::harmony::kSlots> araPendingHash {}, araSentHash {}, araGoodHash {};
    double araPendingSince = 0;
    juce::AudioBuffer<float> araRing, araAligned, araLocal;
    std::atomic<double> araPlayhead { -1.0 };
    int araRingPos = 0, araLogTick = 0;
    // Vorhör-Ton (Sample aus Assets/preview.bin, passend gepitcht)
    struct PreviewSample { int root = 60; std::vector<float> data; };
    std::vector<PreviewSample> previewBank;
    double pvPos = 0, pvEnv = 0, pvStep = 1; int pvNote = -1; const PreviewSample* pvSmp = nullptr;
    km::FdnReverb harmonyVerb;           // REVERB+: großer Extra-Hall nur auf den Chor
    mutable juce::CriticalSection harmonyLock;
    juce::File harmonyDir;
    juce::StringArray slotNames;
    std::vector<juce::File> slotFiles;
    juce::File contentFile;
    std::atomic<uint32_t> slotMask { 0 }, femaleMask { 0 };
    std::atomic<int> choirSlotA { -1 };
    std::array<std::atomic<int>, km::harmony::kSlots> slotKindA {};
    int paramSlot (int i) const { return juce::jlimit (0, km::harmony::kVisible - 1, i); }
    bool slotOnParam (int i);
    float slotPanParam (int i);
    // POP CHOIR: Samples (im Hintergrund geladen) und Klangerzeuger
    std::shared_ptr<const km::choir::Bank> choirBank; juce::File choirBankFile; std::thread choirLoader; std::atomic<bool> choirLoading { false };
    km::choir::PopChoir popChoir; juce::AudioBuffer<float> choirBuf;
    void loadChoirBank (const juce::File&);
    juce::String harmonyErr; bool harmonyErrFromScan = false;
    juce::AudioBuffer<float> harmonyBuf;
    std::atomic<int> harmonyLatency { 0 };

    km::CoreChain core;
    std::atomic<bool> dspReady { false };     // true, sobald prepareToPlay die Kette vorbereitet hat
    std::atomic<bool> warnedNotReady { false }, warnedBigBlock { false };
    juce::SpinLock dspLock;                   // Vorbereitung und Audio-Verarbeitung laufen nie gleichzeitig
    int osCapacity = 0;                       // Blockgröße, für die der Oversampler eingerichtet ist
    km::Doubler harmonyDbl;
    std::array<km::Doubler, km::harmony::kSlots> araDbl;
    std::array<km::VoiceComp, km::harmony::kSlots> araComp;           // ARA: Kompression pro Stimme              // ARA: breiter Doubler pro Stimme (Stadionchor)
    std::array<std::atomic<bool>, km::harmony::kSlots> slotWide {};   // Stimme ist ein Stadionchor -> immer breit            // eigener Doubler für die Harmonien (gleicher Klang wie in der Kette)
    km::CoreChain harmonyCore;          // gleiche Kette (Kompressor usw.) für die Harmonien
    km::ChainMeters harmonyMeters;
    juce::AudioBuffer<float> harmonyCoreBuf;
    km::PostChain post;
    km::BurpBank burpBank;
    km::BurpStage burpStage;            // NICHT DRÜCKEN – ganz vorne, vor allen Effekten
    std::atomic<int> preLatency { 0 };
    km::Denoiser denoiser;              // ENTRAUSCHER – ganz vorne (vor NICHT DRÜCKEN und den Harmonien)
    juce::AudioBuffer<float> dnDelta, deltaRing; int deltaRingPos = 0; float deltaFade = 0.0f;   // Delta-Abhören (Entrauscher + CLEAN UP)
    juce::AudioBuffer<float> coreDeltaRing; int coreDeltaPos = 0;
    km::ChainMeters chainMeters;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    double baseRate = 48000.0, blockPpq = 0.0;
    std::atomic<int> postLatency { 0 };
    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KMVocalPushProcessor)
};
