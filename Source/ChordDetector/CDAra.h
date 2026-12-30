#pragma once
// Chord Detector – ARA-Teil: liest die Akkord-Spur aus dem Projekt, erkennt die Akkorde
// im Hintergrund und legt die Akkord-Folge (Projektzeit) für das große Plugin ab.
#include <JuceHeader.h>
#include "../KMChordLink.h"
#include "../dsp/KMChords.h"
#include "../dsp/KMChordsFull.h"
#include "../dsp/KMSongParts.h"
#include "CDText.h"

#if JucePlugin_Enable_ARA
namespace kmcd
{
    struct SourceData
    {
        juce::String name;
        double sr = 0; long long n = 0; int numCh = 0;
        std::vector<std::vector<float>> audio;
        std::vector<int16_t> chords;                    // pro 10 ms (Quellzeit) – bisherige Erkennung (Einzelspur)
        std::vector<int16_t> chordsFull;                // pro 10 ms – Erkennung für komplette Songs
        std::vector<uint8_t> qualFull;                  // pro 10 ms – Akkordart dazu
        float percussive = 0;                           // Anteil Schlagzeug/Geräusch (für AUTO)
        bool gridUsed = false;                          // Tempo-Raster der DAW wurde benutzt
        std::vector<double> gridUsedBeats;              // mit welchem Raster gerechnet wurde
        std::vector<km::songparts::Part> parts;         // Songteile (Bilder der Quelle)
        std::shared_ptr<const km::chords::full::Result> fullRes;   // Merkmale behalten: Songteile mit dem Songtext neu bestimmen
        bool fullMix = false; bool partsWithText = false;
        std::atomic<int> phase { 0 };                   // Anzeige: 0 = Audio lesen, 1 = Akkorde, 2 = Songteile
        std::atomic<int> state { 0 };                   // 0 wartet, 1 liest, 2 analysiert, 3 fertig, 4 Fehler
        std::atomic<float> progress { 0 };
        std::atomic<bool> dead { false };
        // Songtext (eigener Thread, unabhängig von den Akkorden)
        enum Text { tWait = 0, tListen, tDone };
        std::atomic<int> textState { tWait };
        std::atomic<float> textProgress { 0 };
        std::atomic<int> textStage { 0 };               // 0 = Sprache bestimmen, 1 = Zuhören
        std::atomic<float> textLeft { -1 };             // geschätzte Restzeit in Sekunden, < 0 = noch unbekannt
        juce::CriticalSection textLock;
        std::vector<LyricWord> words;                   // Quellzeit, unter textLock
        juce::String language, textFor;                 // erkannte Sprache; womit gerechnet wurde (Sprache + Modell), unter textLock
        juce::uint64 fingerprint = 0;                   // nur Text-Thread
    };

    class AudioSource : public juce::ARAAudioSource
    {
    public:
        AudioSource (juce::ARADocument* d, ARA::ARAAudioSourceHostRef h) : juce::ARAAudioSource (d, h) {}
        ~AudioSource() override { data->dead = true; }
        std::shared_ptr<SourceData> data { std::make_shared<SourceData>() };
    };

    class Document;

    class Renderer : public juce::ARAPlaybackRenderer
    {
    public:
        Renderer (ARA::PlugIn::DocumentController* dc, Document& d) : juce::ARAPlaybackRenderer (dc), doc (d) {}
        void prepareToPlay (double sampleRate, int maximumSamplesPerBlock, int numChannels,
                            juce::AudioProcessor::ProcessingPrecision precision, AlwaysNonRealtime alwaysNonRealtime) override
        {
            juce::ARAPlaybackRenderer::prepareToPlay (sampleRate, maximumSamplesPerBlock, numChannels, precision, alwaysNonRealtime);
            sr = sampleRate;
        }
        bool processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                           const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept override;
        Document& doc;
    private:
        double sr = 48000;
    };

    class Document : public juce::ARADocumentControllerSpecialisation, private juce::Thread
    {
    public:
        Document (const ARA::PlugIn::PlugInEntry* entry, const ARA::ARADocumentControllerHostInstance* instance);
        ~Document() override;

        juce::ReadWriteLock modelLock;
        kmchord::Timeline timeline() { const juce::ScopedLock sl (tlLock); return current; }

        // manuelle Korrekturen (Projektzeit): chord = root*2+moll, -1 = kein Akkord
        struct Override { double t = 0; int chord = -1; };
        void setOverride (double t0, double t1, int chord);          // ersetzt alle Korrekturen in [t0, t1) durch eine
        void clearOverrides (double t0, double t1);
        juce::MemoryBlock saveOverrides();
        void loadOverrides (const void* data, size_t size);

        // Live-Fortschritt fürs Editor-Fenster (auch während der Worker mitten in einer Analyse steckt)
        // liefert false, wenn gerade nichts analysiert wird; p = 0..1 über alle Aufnahmen, phase = Schritt der laufenden
        bool liveProgress (float& p, int& phase, int& done, int& total);

        // Erkennungsart: 0 = AUTO, 1 = EINZELSPUR (bisherige Erkennung), 2 = KOMPLETTER SONG
        void setMode (int m) { mode = juce::jlimit (0, 2, m); dirty = true; notify(); }
        int getMode() const { return mode.load(); }
        std::atomic<int> detectedFull { 0 }, detectedTotal { 0 };   // AUTO: wie viele Aufnahmen als kompletter Song erkannt
        std::atomic<bool> anyGrid { false };

        // Songtext: 0 = aus, 1 = Sprache automatisch, 2 = Deutsch, 3 = Englisch
        void setTextMode (int m) { textMode = juce::jlimit (0, 3, m); { const juce::ScopedLock sl (textErrLock); textErr.clear(); } dirty = true; textThread.notify(); notify(); }
        int getTextMode() const { return textMode.load(); }
        void loadModel() { { const juce::ScopedLock sl (textErrLock); textErr.clear(); } wantModel = true; textThread.notify(); }
        enum TextPhase { textOff = 0, textIdle, textNoModel, textDownload, textListening, textReady, textError };
        struct TextInfo { int phase = textOff; float progress = 0; juce::String error; int words = 0; juce::String language; int stage = 1; float secondsLeft = -1; };
        TextInfo textInfo();

    protected:
        void willBeginEditing (juce::ARADocument*) override { modelLock.enterWrite(); }
        void didEndEditing (juce::ARADocument*) override    { modelLock.exitWrite(); dirty = true; captureGrid(); notify(); }
        void doUpdateMusicalContextContent (juce::ARAMusicalContext*, juce::ARAContentUpdateScopes) override { gridChanged = true; }
        juce::ARAAudioSource* doCreateAudioSource (juce::ARADocument* d, ARA::ARAAudioSourceHostRef h) noexcept override { return new AudioSource (d, h); }
        void didEnableAudioSourceSamplesAccess (juce::ARAAudioSource* src, bool enable) override;
        void doUpdateAudioSourceContent (juce::ARAAudioSource* src, juce::ARAContentUpdateScopes scope) override;
        juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override { return new Renderer (getDocumentController(), *this); }
        bool doRestoreObjectsFromStream (juce::ARAInputStream&, const juce::ARARestoreObjectsFilter*) noexcept override;
        bool doStoreObjectsToStream (juce::ARAOutputStream&, const juce::ARAStoreObjectsFilter*) noexcept override;

    private:
        struct TextThread : juce::Thread { explicit TextThread (Document& d) : juce::Thread ("KM CD Songtext"), doc (d) {} void run() override { doc.runText(); } Document& doc; } textThread { *this };
        void runText();
        void partsFromText (SourceData& sd);            // Songteile mit Songtext neu (Text-Thread)
        std::vector<std::shared_ptr<SourceData>> textTodo (const juce::String& want);
        std::atomic<int> textMode { 1 };
        std::atomic<bool> wantModel { false }, downloading { false };
        std::atomic<float> downloadProgress { 0 };
        juce::CriticalSection textErrLock; juce::String textErr; TextInfo lastInfo;        // beides unter textErrLock
        uint64_t lastText = 0; double nextCheck = 0, nextShow = 0; juce::CriticalSection rebuildLock;
        void run() override;
        void startLoading (AudioSource* src);
        bool doOneLoad();
        void rebuildTimeline();
        void analyse (SourceData& sd, const std::vector<double>* grid);
        void captureGrid();                              // Message-Thread: Tempo-Raster pro Aufnahme (Quellzeit) merken
        std::vector<double> gridFor (const SourceData* sd);
        std::atomic<int> mode { 0 };
        std::atomic<bool> gridChanged { false };
        juce::CriticalSection gridLock;
        std::vector<std::pair<const SourceData*, std::vector<double>>> grids;   // Schläge in Bildern (10 ms) der Quelle
        double reanalyseAt = 0;

        struct Load { std::shared_ptr<SourceData> sd; juce::ARAAudioSourceReader* reader = nullptr; };
        juce::CriticalSection loadLock;
        std::vector<Load> loads;
        std::atomic<bool> dirty { true };
        juce::CriticalSection tlLock;
        kmchord::Timeline current;
        uint64_t lastWritten = 0;
        int lastState = -1;
        juce::int64 stampCounter = 0;
        juce::CriticalSection ovLock;
        std::vector<Override> overrides;
    };
}
#endif
