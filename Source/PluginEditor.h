#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "KMGui.h"
#include "KMScopeDraw.h"

//==============================================================================
class MainMeters : public juce::Component
{
public:
    bool setValues (float downDb, float upDb, float netDb, float limitDb, float inPk, float outPk);   // true = neu zeichnen
    void paint (juce::Graphics&) override;
private:
    float down = 0, up = 0, net = 0, hold = 0, lim = 0, in = -60, out = -60;
    float pDown = -1, pUp = -1, pIn = -1, pOut = -1, pHold = -1, pNet = -100;
};

//==============================================================================
// Zwei Bypass-Schieber in der De-Harsh-Grafik: nur zwischen den Schiebern wird reduziert
class HarshRange : public juce::Component, public juce::SettableTooltipClient
{
public:
    HarshRange (juce::AudioProcessorValueTreeState&, int numBands);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::Rectangle<float> area() const;        // Balkenbereich (identisch zur Grafik)
    float lo = 1000.0f, hi = 15000.0f;
private:
    float xFor (float hz, bool upper) const;
    float hzFor (float x, bool upper) const;
    int n; int drag = -1;
    std::unique_ptr<juce::ParameterAttachment> aLo, aHi;
};

//==============================================================================
// Low Cut / High Cut eines Effekts als zwei Schieber links/rechts in der Effektgrafik (20 Hz … 20 kHz, logarithmisch)
class FreqRange : public juce::Component, public juce::SettableTooltipClient
{
public:
    FreqRange (juce::AudioProcessorValueTreeState&, const juce::String& lowCutId, const juce::String& highCutId);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    float lo = 100.0f, hi = 10000.0f;
private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (8, 6); }
    float xFor (float hz) const;
    float hzFor (float x) const;
    int drag = -1;
    juce::RangedAudioParameter* pLo = nullptr; juce::RangedAudioParameter* pHi = nullptr;
    std::unique_ptr<juce::ParameterAttachment> aLo, aHi;
};

//==============================================================================
// 3-Band-EQ (Tiefen, Mitten, Höhen) als ziehbare Punkte über einer Effektgrafik: links/rechts = Frequenz, hoch/runter = Pegel
class EqNodes : public juce::Component, public juce::SettableTooltipClient
{
public:
    EqNodes (juce::AudioProcessorValueTreeState&, const juce::String ids[6]);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool hitTest (int x, int y) override;
private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (8, 10); }
    float xFor (float hz) const; float hzFor (float x) const;
    float yFor (float db) const; float dbFor (float y) const;
    juce::Point<float> nodePos (int k) const { return { xFor (v[(size_t) (2 * k)]), yFor (v[(size_t) (2 * k + 1)]) }; }
    int nodeAt (juce::Point<float>) const;
    double responseDb (double hz) const;
    std::array<float, 6> v {};
    std::array<juce::RangedAudioParameter*, 6> p {};
    std::array<std::unique_ptr<juce::ParameterAttachment>, 6> att;
    int drag = -1, hover = -1;
};

//==============================================================================
// Kinderchor: Tonhöhen der letzten 2 Takte wie im MIDI-Fenster + Grenz-Schieber (rastet auf Halbtönen ein)
class ChoirRoll : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ChoirRoll (juce::AudioProcessorValueTreeState&);
    void push (float hz, float bpm);           // aus dem GUI-Timer
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    juce::Rectangle<float> area() const;
    float yForBoundary (int note) const;       // Unterkante der Notenzeile
    int noteAt (float y) const;
    void updateRange();
    int limitMidi() const { return choices::choirFirstMidi + limitIdx; }
    void setLimit (int midi, bool gesture);
    static constexpr int kHist = 1024;
    std::array<float, kHist> hMidi {}; std::array<double, kHist> hTime {};
    int hw = 0; double windowSec = 4.0;
    int lo = 57, hi = 76, limitIdx = 21;
    bool dragging = false;
    std::unique_ptr<juce::ParameterAttachment> att;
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
    void lookAndFeelChanged() override;

private:
    void renderStatic (juce::Graphics&);
    void dim (std::initializer_list<juce::Component*>, bool on);

    KMVocalPushProcessor& proc;
    kmui::BackgroundCache cache;

    // MAIN
    kmui::Knob push, gain, tone, body, mix;
    kmui::Toggle limiter;
    kmui::Segments compSel; int shownComp = -1;
    MainMeters meters;
    kmui::PowerButton mainPower;   // MAIN an/aus
    juce::TextButton pushXBtn { "+" };   // EXTREME: PUSH 100 .. 200 %
    juce::TextButton bodyXBtn { "+" };   // LOW END+: BODY bis 200 %
    struct EqOpenButton : juce::Button                   // großer MANUAL-EQ-Knopf (zeichnet eine kleine EQ-Kurve)
    {
        EqOpenButton() : juce::Button ("MANUAL EQ") {}
        std::function<bool()> isActive;                  // EQ an und mindestens ein Band benutzt -> Kurve farbig
        void paintButton (juce::Graphics&, bool hi, bool down) override;
    };
    EqOpenButton eqBtn;                                  // öffnet das EQ-Fenster
public:
    std::unique_ptr<juce::Component> eqWindow;
    void openEq();
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> pushXAtt, bodyXAtt; bool pushXShown = false, bodyXShown = false, eqActShown = false;
    // CLEAN UP
    kmui::PowerButton cleanPower;
    kmui::VisualScreen riderScreen { "INPUT RIDER" }, deessScreen { "DE-ESSER" }, breathScreen { "BREATH" },
                       harshScreen { "DE-HARSH" }, dereverbScreen { "DE-REVERB" }, depopScreen { "PLOSIVE + KLICKS" };
    kmui::Knob lift, tame;
    kmui::Knob deess, breath, deharsh, dereverb, depop, denoise;
    // Delta: nur hören, was das Modul herausnimmt (DE-ESSER, BREATH, DE-REVERB, DE-POP, ENTRAUSCHER)
    std::array<juce::TextButton, 5> deltaBtn;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, 5> deltaAtt;
    HarshRange harshRange;
    // COLOR
    kmui::PowerButton satPower, lofiPower, dblPower;
    kmui::VisualScreen satScreen { "" }, lofiScreen { "" };
    kmui::TileSelector satTypes, lofiTypes;
    kmui::Knob satAmt, lofiAmt, width;
    // SPACE
    kmui::PowerButton spacePower;
    kmui::Toggle dlyOn, revOn, dlyExt, revExt;     // ARA EXTENDED: Harmonie-Versionen (Reiter HARMONIC FX)
    juce::Label dlyHfxNote, revHfxNote;            // Hinweis: Modul durch HARMONIC FX ersetzt
public:
    std::function<void()> onOpenHfx;
private:
    kmui::VisualScreen dlyScreen { "" }, revScreen { "" };
    kmui::TileSelector dlyTypes, revTypes;
    kmui::Choice dlyDiv;
    kmui::Knob dlyFb, dlyMix, dlyDuck, dlyWidth, revSize, revMix, revDuck;

    std::array<float, 140> riderHist {}, breathLvl {}, breathFlag {};
    int riderPos = 0, breathPos = 0;
    float popV = 0, clickV = 0, breathV = 0, pBreath = -1, pPop = -1;
    std::array<float, km::DeHarsh::kBands> harsh {};
    std::array<float, km::DeHarsh::kBands> harshL {};      // Spektrum (Pegel je Band)
    kmscope::Hist chainH, spaceH;                           // feine Messverläufe (Kette, Delay/Hall)
    float satPk = 0.0f, refShown = -30.0f;
    int scrollTick = 0;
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
    ~CreativePage() override { if (rollBox != nullptr) delete rollBox.getComponent(); }
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (float phase);

private:
    kmscope::Hist creH;                               // Pegelverläufe der Ebenen
    void renderStatic (juce::Graphics&);
    KMVocalPushProcessor& proc;
    kmui::BackgroundCache cache;
    struct Card
    {
        juce::String title, text;
        std::unique_ptr<kmui::VisualScreen> screen;
        std::unique_ptr<kmui::Fader> fader;
        std::unique_ptr<kmui::Toggle> solo;
        std::unique_ptr<kmui::PowerButton> power;
        juce::Rectangle<int> bounds;
    };
    std::array<Card, km::cfCount> cards;
    kmui::Segments revDiv, gateDiv, octMode;
    kmui::MiniSlider monsterL, monsterR;                             // MONSTER GANG
    kmui::MiniSlider glideLen, glideDepth, glideStart, glideTempo;    // GLIDE REVERB
    FreqRange glideCut, octCut;                                       // Low/High Cut in der Grafik
    ChoirRoll choirRoll;                         // öffnet sich erst per Knopf (Popup)
    juce::TextButton choirOpen;
    juce::Component::SafePointer<juce::CallOutBox> rollBox;
    int shownLimit = -1;
    // PITCHDOWN-Karte
    juce::Rectangle<int> pitchCard;
    kmui::VisualScreen pitchScreen { "" };
    kmui::Toggle pitchOn;
    kmui::Segments pitchMode;
    kmui::Choice pitchTime;
    kmui::Knob pitchDepth;
    kmui::Fader pitchLevel;
    std::array<float, km::cfCount> lv {};
    float pitchHz = 0; bool choirLowNow = false;
    int latMs = 0;
    float ph = 0;
};

//==============================================================================
// HARMONY: Bühne (Ziehen = Stereoposition) + Stimmen-Kacheln
class HarmonyStage : public juce::Component, public juce::SettableTooltipClient, public juce::DragAndDropTarget
{
public:
    explicit HarmonyStage (KMVocalPushProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    // Stimme aus den Kacheln auf die Bühne ziehen = einschalten und dort hinstellen
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void update (const juce::StringArray& names, float phase);
    std::function<void (int)> onSelect;
    int selected = -1;
private:
    juce::Point<float> figurePos (int slot) const;
    float depthY (float depth) const;
    float halfWidth (float depth) const;
    juce::Point<float> grabOffset;
    float figureScale (int slot) const;
    int hit (juce::Point<float>) const;
    KMVocalPushProcessor& proc;
    juce::StringArray names;
    juce::String hint;
    std::array<float, km::harmony::kSlots> lvl {};
    int dragging = -1; float ph = 0; bool dropHover = false;
};

class VoiceTile : public juce::Component, public juce::SettableTooltipClient
{
public:
    VoiceTile (KMVocalPushProcessor&, int slot);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void setVoice (const juce::String& name, int mode, float level, int note, bool sel, float araDone = -1.0f);
    const int slot;
    std::function<void (int)> onSelect;
    std::function<void()> onEmptyClick;
private:
    KMVocalPushProcessor& proc;
    juce::String name;
    int mode = 0, note = -1; float meter = 0, araDone = -1.0f; bool selected = false;
    kmui::MiniSlider level;
    kmui::Segments octave;
    kmui::Choice interval, midiNote;
    juce::TextButton soloBtn { "S" };
    juce::AudioProcessorValueTreeState::ButtonAttachment soloAtt;
    int special = 0;      // 0 normal, 2 Pop Choir, 3 Flüstern
};

// Tastatur (eine Oktave ab dem Grundton): welche Töne darf die ausgewählte Stimme singen? Klick = Ton an/aus.
// Live: der Ton, den diese Stimme gerade singt, leuchtet.
class NoteKeys : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit NoteKeys (KMVocalPushProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void update (int slot, const juce::String& voiceName, bool female, int tonic, bool minor, int singing);
private:
    struct Key { int midi; juce::Rectangle<float> r; bool black; };
    std::vector<Key> keys;
    void layoutKeys();
    juce::Rectangle<float> keyArea() const;
    KMVocalPushProcessor& proc;
    juce::TextButton allBtn { "AUF ALLE" };
    int slot = -1, tonic = 0, singing = -1, mask = 0, scale = 0; bool minor = false, female = false;
    juce::String name;
};

// Statuszeile: was die Harmony Engine gerade macht (ARA-Hintergrundberechnung oder Echtzeit)
class AraStrip : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    juce::String roles;
    void update (const kmara::Status& s, bool realtimeActive, int latencyMs, float phase) { st = s; live = realtimeActive; latMs = latencyMs; ph = phase; repaint(); }
private:
    kmara::Status st;
    bool live = false; int latMs = 0; float ph = 0;
};

class HarmonyPage : public juce::Component, public juce::DragAndDropContainer
{
public:
    explicit HarmonyPage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (float phase);
private:
    void renderStatic (juce::Graphics&);
    void chooseFolder();
    void select (int slot);
    void showChordHelp();
    void showPresetMenu();
    void saveHarmonyPresetDialog();
    KMVocalPushProcessor& proc;
    juce::TextButton presetBtn;           // HARMONY-Presets (wo früher GPU/CPU war)
    std::unique_ptr<juce::AlertWindow> saveDlg;
    juce::TextButton helpBtn { "?" };
    kmui::BackgroundCache cache;
    juce::Rectangle<int> leftCard, stageCard, tilesCard, specialArea; int specialSepX = 0;
    juce::TextButton folderBtn;
    juce::ComboBox speedSel;              // KI-TEMPO: SCHONEND / NORMAL / SCHNELL (pro Rechner)
    kmui::Segments modeSel;
    juce::OwnedArray<juce::TextButton> keyBtns;
    juce::TextButton sharpBtn { "#" }, flatBtn { "b" }, majBtn { "MAJOR" }, minBtn { "MINOR" };
    void resetMasksToKey();
    int keyNote = 2, keyAcc = 0; bool keyMinorSel = false;
    kmui::Fader master, feeling, humanize, reverbPlus, doubler, compression;
    int laidOutMode = -1;          // Fader-Länge hängt vom Modus ab (bei TONART brauchen die Tasten Platz)
    kmui::VisualScreen modeScreen { "" };
    HarmonyStage stage;
    juce::TextButton leadMuteBtn, clearBtn;
    juce::AudioProcessorValueTreeState::ButtonAttachment leadMuteAtt;
    NoteKeys noteKeys;
    AraStrip araStrip;
    kmara::Status araSt;
    juce::OwnedArray<VoiceTile> tiles;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::StringArray names;
    juce::String folderText, errText, backend { "-" };
    int mode = 0, keyTonic = 0, chordRoot = -1, loaded = 0, midiHeld = 0; float scDb = -100.0f; bool detectorOk = false; bool keyKnown = false; bool keyMinor = false, chordMinor = false, overload = false, active = false, loading = false;
    float cpu = 0;
    int slowTick = 0, rescanCount = 0, logCount = 0;
};

//==============================================================================
class ThemeButton : public juce::Button
{
public:
    ThemeButton() : juce::Button ("theme") {}
    void paintButton (juce::Graphics&, bool hi, bool down) override;
};

// AA-Knopf: öffnet den Regler für die Schriftgröße
class FontSizeButton : public juce::Button
{
public:
    FontSizeButton() : juce::Button ("fontsize") {}
    void paintButton (juce::Graphics&, bool hi, bool down) override;
    bool open = false;
};

// Kleines Fenster: A  ——o——  A   100 %   (Doppelklick auf den Regler = normal)
class FontSizePanel : public juce::Component
{
public:
    explicit FontSizePanel (std::function<void (float, bool)> apply);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void step (int d);
public:
    void sync();                                    // Regler auf die aktuelle Schriftgröße stellen
private:
    std::function<void (float, bool)> onApply;      // (Faktor, endgültig = speichern)
    juce::TextButton smaller { "A" }, bigger { "A" };
    juce::Slider slider;
};

//==============================================================================
// Verstecktes Gadget: kleiner roter Punkt im Footer -> Panel mit dem großen roten Knopf
class BigRedButton : public juce::Button
{
public:
    BigRedButton (juce::AudioProcessorValueTreeState& s);
    void paintButton (juce::Graphics&, bool hi, bool down) override;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

class DontPushPanel : public juce::Component
{
public:
    explicit DontPushPanel (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    BigRedButton button;
    kmui::HFader amount;
};

//==============================================================================
// HARMONIC FX: Harmonie-Delay und Akkord-Hall (ARA EXTENDED) mit Visualisierung
class HarmonicFxPage : public juce::Component
{
public:
    explicit HarmonicFxPage (KMVocalPushProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (float phase);
private:
    void renderStatic (juce::Graphics&);
    void drawChords (juce::Graphics&, juce::Rectangle<float>);
    void drawDelay (juce::Graphics&, juce::Rectangle<float>);
    void drawReverb (juce::Graphics&, juce::Rectangle<float>);
    KMVocalPushProcessor& proc;
    kmui::BackgroundCache cache;
    juce::Rectangle<int> chordCard, dlyCard, revCard;
    juce::Rectangle<float> laneL, laneR;                 // Lanes im Delay-Bildschirm (für die Knöpfe darin)
    kmui::PowerButton dlyPower, revPower;
    kmui::VisualScreen chordScreen { "" }, dlyScreen { "" }, revScreen { "" };
    juce::ComboBox dlyDivL, dlyDivR, dlyRoleL, dlyRoleR;
    std::unique_ptr<juce::ComboBoxParameterAttachment> attDivL, attDivR, attRoleL, attRoleR;
    kmui::Segments dlyMode, dlyOct, revType, revVoicing;
    kmui::Toggle dlyOrbit, revOrbit;
    FreqRange dlyFilter; EqNodes revEq;
    kmui::MiniSlider dlyMix, dlyFb, dlyDuck, dlyOrbitRate, revMix, revSize, revGlide, revDuck, revOrbitRate, revVocal, revSynth;
    juce::TextButton fxMuteBtn; juce::AudioProcessorValueTreeState::ButtonAttachment fxMuteAtt;
    km::hfx::Meters m;
    std::shared_ptr<const kmchord::Timeline> tl;
    static constexpr int kHist = 300;
    std::array<std::array<float, kHist>, km::hfx::kMaxRevVoices> revHist {};
    std::array<std::array<float, kHist>, km::hfx::kMaxRevVoices> revLvlHist {};
    std::array<float, kHist> leadHist {};
    int histPos = 0; float ph = 0, leadRef = 62.0f;
};

// Geheime Funktion: erscheint mittig über dem Plugin, Hintergrund unscharf (erst Sicherheitsabfrage, dann das Gadget)
class SecretOverlay : public juce::Component
{
public:
    SecretOverlay (juce::Component& host, KMVocalPushProcessor& p, std::function<void()> onClose);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    void showGadget();
    KMVocalPushProcessor& proc;
    std::function<void()> closeFn;
    juce::Image blurred;
    juce::Rectangle<int> card;
    bool gadget = false;
    juce::TextButton yes { "JA" }, no { "NEIN" };
    std::unique_ptr<DontPushPanel> panel;
};

// Geheimer Zugang: Faust neben "VOCAL PUSH" – 3x klicken, Sicherheitsabfrage, dann das Gadget
class FistButton : public juce::Component
{
public:
    explicit FistButton (KMVocalPushProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void tick (float phase) { ph = phase; if (press > 0.0f) press = juce::jmax (0.0f, press - 0.2f); if (active() || press > 0.0f) repaint(); }
    void mouseUp (const juce::MouseEvent&) override {}
private:
    bool active() const;
    void openGadget();
    std::unique_ptr<SecretOverlay> overlay;
    float press = 0;
    KMVocalPushProcessor& proc;
    bool hover = false; float ph = 0;
    std::array<double, 3> clicks { -10.0, -10.0, -10.0 };
};

//==============================================================================
class KMVocalPushEditor : public juce::AudioProcessorEditor, private juce::Timer
                       #if JucePlugin_Enable_ARA
                        , public juce::AudioProcessorEditorARAExtension
                       #endif
{
public:
    explicit KMVocalPushEditor (KMVocalPushProcessor&);
    ~KMVocalPushEditor() override;

    void paint (juce::Graphics&) override {}
    void resized() override;
    // v20.5: Oberfläche mit dem Software-Renderer zeichnen statt mit Direct2D (d2d1.dll stürzte auf manchen Rechnern ab)
    void parentHierarchyChanged() override { useSoftwareRenderer(); }
    void visibilityChanged() override { useSoftwareRenderer(); }
    void useSoftwareRenderer()
    {
        if (auto* peer = getPeer())
        {
            const int i = peer->getAvailableRenderingEngines().indexOf ("Software Renderer");
            if (i >= 0 && peer->getCurrentRenderingEngine() != i) peer->setCurrentRenderingEngine (i);
        }
    }

    static constexpr int W = 1400, H = 760;

private:
    std::unique_ptr<juce::Component> intro;   // Start-Animation (nur beim ersten Öffnen nach DAW-Start)
    struct Content : public juce::Component
    {
        Content (KMVocalPushProcessor&, kmui::LookAndFeel&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void tick();
        void showPage (int);
        void toggleTheme();
        void openFontSize();
        void showFontSize (bool show);
        void mouseDown (const juce::MouseEvent&) override;
        bool keyPressed (const juce::KeyPress&) override;
        void applyFontScale (float s, bool save);

        void refreshPresets();
        void presetChosen();
        void stepPreset (int);
        void savePreset();
        void importPresets();

        KMVocalPushProcessor& proc;
        kmui::LookAndFeel& lnf;
        kmui::BackgroundCache cache;
        juce::Image logo;
        ChainPage chain;
        CreativePage creative;
        HarmonyPage harmony;
        HarmonicFxPage hfxPage;
        juce::TextButton pageChain { "VOCAL CHAIN" }, pageCreative { "CREATIVE" }, pageHarmony { "HARMONY" }, pageHfx { "HARMONIC FX" };
        kmui::PowerButton chainBypass, creativeBypass, harmonyBypass, hfxBypass;     // Modul-Bypass direkt im Seiten-Button
        FistButton fist;
        ThemeButton themeBtn;
        FontSizeButton fontBtn;
        FontSizePanel fontPanel { [this] (float s, bool save) { applyFontScale (s, save); } };
        kmui::HFader output;
        juce::ComboBox presetBox;
        juce::TextButton prev { "<" }, next { ">" }, save { "SAVE" };
        juce::Array<juce::File> userFiles;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::TooltipWindow tooltips { this, 700 };
        juce::TextButton langEn { "EN" }, langDe { "DE" };     // Sprache (unten in der Fußzeile)
        std::function<void()> onLanguageChanged;
        int currentPage = 0;
        float phase = 0;
    };

    void timerCallback() override;

    void rebuildContent();
    kmui::LookAndFeel lnf;
    std::unique_ptr<Content> content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KMVocalPushEditor)
};
