#pragma once
// KieseMusic Vocal Push – ARA (Reaper, Cubase, Studio One, Logic …)
// Im ARA-Modus liest das Plugin die Gesangsaufnahme direkt aus dem Projekt und rechnet die Harmonien
// in Ruhe im Hintergrund aus (kein Echtzeit-Druck, keine Verzögerung). Beim Abspielen werden die fertigen
// Stimmen nur noch gemischt – Lautstärke und Stereoposition wirken sofort, ohne Neuberechnung.
#include <JuceHeader.h>
#include "dsp/KMHarmony.h"
#include "KMChordLink.h"
#include "KMLang.h"

namespace kmara
{
    // Was eine Plugin-Instanz berechnet haben möchte
    struct SlotJob
    {
        bool on = false;
        juce::String name;
        juce::File voiceFile;
        int octave = 0, interval = 0;
        int noteMask = 0xFFF;              // erlaubte Töne (nur TONART)
        uint64_t hash = 0;                 // alles, was das Ergebnis verändert
    };
    struct Request
    {
        juce::File contentFile;
        int mode = 0, keyTonic = 0; bool keyMinor = false;
        float feeling = 0.5f;
        std::array<SlotJob, km::harmony::kSlots> slot {};
        std::array<uint64_t, km::harmony::kSlots> keep {};   // ältere Berechnung, die weiterspielt, bis die neue fertig ist
        std::shared_ptr<const kmchord::Timeline> chords;     // BEAT über ARA: Akkord-Folge vom Chord Detector
        uint64_t chordHash = 0;
        void computeHashes();
        bool anyOn() const { for (auto& s : slot) if (s.on) return true; return false; }
    };

    // Statusanzeige für die Oberfläche
    struct RegionStatus { double start = 0, end = 0; juce::String name; float done = 0; int audioState = 0; bool working = false; };
    struct Status
    {
        enum Phase { idle = 0, readingAudio, loadingModels, computing, ready, error, notAvailable, noVoices, noAudio };
        bool bound = false;                 // läuft als ARA
        int phase = idle;
        juce::String activity, detail;
        float overall = 0;                  // 0..1
        double etaSeconds = -1;
        std::array<float, km::harmony::kSlots> slotDone {};   // -1 = Stimme aus
        std::vector<RegionStatus> regions;
        double songStart = 0, songEnd = 0, playhead = -1;
    };
}

namespace kmara
{
    // Diagnose: hat der Host ARA überhaupt angefragt? (für die Statuszeile und das Protokoll)
    struct Diag { std::atomic<int> factory { 0 }, documents { 0 }, renderers { 0 }, binds { 0 }; };
    Diag& diag();
    void log (const juce::String& line);      // %APPDATA%/KieseMusic/VocalPush_ARA_Protokoll.txt
    constexpr bool compiledWithAra()
    {
       #if JucePlugin_Enable_ARA
        return true;
       #else
        return false;
       #endif
    }
}

#if JucePlugin_Enable_ARA
namespace kmara
{
    struct VoiceCache
    {
        uint64_t hash = 0;
        std::vector<float> data;
        std::vector<int8_t> notes;              // gesungener Ton pro Bild (100/s), -1 = keiner
        std::atomic<long long> valid { 0 };     // bis hierhin schon berechnet
        std::atomic<bool> done { false };
        double unwantedSince = 0;               // wird erst nach einer Weile verworfen (schnelles Wieder-Einschalten)
    };

    struct SourceData
    {
        juce::String name, persistentId;
        double sr = 0; long long n = 0; int numCh = 0;
        std::vector<std::vector<float>> audio;
        std::atomic<int> state { 0 };           // 0 wartet auf Zugriff, 1 liest, 2 bereit, 3 Fehler
        std::atomic<float> loadProgress { 0 };
        std::atomic<bool> dead { false };
        std::atomic<double> songOffset { 0.0 };   // Projektzeit = Quellzeit + songOffset (erste Region dieser Aufnahme)
        juce::SpinLock lock;
        std::vector<std::shared_ptr<VoiceCache>> caches;

        VoiceCache* findRealtime (uint64_t h) noexcept
        {
            const juce::SpinLock::ScopedTryLockType tl (lock);
            if (! tl.isLocked()) return nullptr;
            for (auto& c : caches) if (c->hash == h) return c.get();
            return nullptr;
        }
        std::shared_ptr<VoiceCache> find (uint64_t h)
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            for (auto& c : caches) if (c->hash == h) return c;
            return nullptr;
        }
    };

    class AudioSource : public juce::ARAAudioSource
    {
    public:
        AudioSource (juce::ARADocument* d, ARA::ARAAudioSourceHostRef h) : juce::ARAAudioSource (d, h) {}
        ~AudioSource() override { data->dead = true; }
        std::shared_ptr<SourceData> data { std::make_shared<SourceData>() };
    };

    class Document;

    // Mischung der fertigen Stimmen (Pegel/Panorama pro Stimme + welche Berechnung)
    struct Mix
    {
        bool harmonies = false;
        std::array<float, km::harmony::kSlots> gl {}, gr {};
        std::array<uint64_t, km::harmony::kSlots> hash {}, fallback {};
        float humanize = 0.0f;
        km::HumanizeReader* readers = nullptr;            // pro Stimme (gehört der Plugin-Instanz)
        float* xfade = nullptr;                           // pro Stimme: 0 = alte Berechnung, 1 = neue
        int* noteNow = nullptr;                           // pro Stimme: gerade gesungener Ton (für die Tastatur), -1 = keiner
        std::array<bool, km::harmony::kSlots> wide {};    // Stimme immer mit breitem Doubler (Stadionchor)
        km::Doubler* doublers = nullptr;                  // pro Stimme (gehört der Plugin-Instanz)
        km::VoiceComp* comps = nullptr;                   // Kompression pro Stimme (gehört der Plugin-Instanz)
        float compression = 0.0f;
    };

    class Renderer : public juce::ARAPlaybackRenderer
    {
    public:
        Renderer (ARA::PlugIn::DocumentController* dc, Document& d) : juce::ARAPlaybackRenderer (dc), doc (d) { ++diag().renderers; log ("Renderer erzeugt"); }
        void prepareToPlay (double sampleRate, int maximumSamplesPerBlock, int numChannels,
                            juce::AudioProcessor::ProcessingPrecision precision, AlwaysNonRealtime alwaysNonRealtime) override;
        bool processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                           const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept override;

        Mix mix;                                // vom Prozessor vor jedem Block gesetzt
        juce::AudioBuffer<float> harm;          // berechnete Harmonien für diesen Block (Stereo)
        std::atomic<double> playheadSeconds { -1.0 };
        std::atomic<bool> playing { false };
        Document& doc;
    private:
        double sr = 48000;
    };

    class Document : public juce::ARADocumentControllerSpecialisation, private juce::Thread
    {
    public:
        Document (const ARA::PlugIn::PlugInEntry* entry, const ARA::ARADocumentControllerHostInstance* instance);
        ~Document() override;

        juce::ReadWriteLock modelLock;           // beim Bearbeiten des Projekts gesperrt

        // Instanzen melden, was sie brauchen (Message-Thread)
        void setRequest (const void* instance, const Request& req, const std::vector<std::shared_ptr<SourceData>>& sources);
        void removeRequest (const void* instance);
        Status makeStatus (const Request& req, const std::vector<juce::ARAPlaybackRegion*>& regions, double playhead, bool playing);

        // Aufnahme (Lead) einer Region in einen Block mischen – Echtzeit-tauglich
        static void mixLead (juce::ARAPlaybackRegion* region, double t0, double sr, juce::AudioBuffer<float>& lead) noexcept;
        // fertige Harmonien für einen Block: regions = Regionen der Wiedergabe-Instanz, nullptr = alle Regionen des Dokuments
        // (Reaper Track-FX: Wiedergabe liegt bei einer zweiten, unsichtbaren Instanz). Mit HUMANIZE und alter Version als Ersatz.
        bool renderHarmony (const std::vector<juce::ARAPlaybackRegion*>* regions, double t0, double sr, int n,
                            float* hl, float* hr, const Mix& mix) noexcept;
        std::vector<juce::ARAPlaybackRegion*> allRegions();

    protected:
        void willBeginEditing (juce::ARADocument*) override { modelLock.enterWrite(); }
        void didEndEditing (juce::ARADocument*) override    { modelLock.exitWrite(); }
        juce::ARAAudioSource* doCreateAudioSource (juce::ARADocument* d, ARA::ARAAudioSourceHostRef h) noexcept override { return new AudioSource (d, h); }
        void didEnableAudioSourceSamplesAccess (juce::ARAAudioSource* src, bool enable) override;
        void didUpdateAudioSourceProperties (juce::ARAAudioSource* src) override;
        void doUpdateAudioSourceContent (juce::ARAAudioSource* src, juce::ARAContentUpdateScopes scope) override;
        juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override { return new Renderer (getDocumentController(), *this); }
        bool doRestoreObjectsFromStream (juce::ARAInputStream&, const juce::ARARestoreObjectsFilter*) noexcept override { return true; }
        bool doStoreObjectsToStream (juce::ARAOutputStream&, const juce::ARAStoreObjectsFilter*) noexcept override { return true; }

    private:
        void run() override;
        void startLoading (AudioSource* src);
        bool doOneLoad();
        bool doOneJob();
        void collectGarbage();
        bool isWanted (const SourceData* sd, uint64_t hash);

        struct Inst { Request req; std::vector<std::shared_ptr<SourceData>> sources; };
        juce::CriticalSection reqLock;
        std::map<const void*, Inst> instances;
        std::atomic<int> generation { 0 };

        struct Load { std::shared_ptr<SourceData> sd; juce::ARAAudioSourceReader* reader = nullptr; };
        juce::CriticalSection loadLock;
        std::vector<Load> loads;

        // laufende Berechnung (für die Anzeige)
        juce::CriticalSection jobLock;
        struct Current
        {
            const SourceData* sd = nullptr;
            std::vector<uint64_t> hashes;
            juce::String what;
            int phase = 0;
            float progress = 0;
            double started = 0;
            juce::String error;
        } current;
        double throughput = 0;                   // berechnete Sekunden Audio (× Stimmen) pro Sekunde
        juce::String lastError;

        struct Grave { std::shared_ptr<VoiceCache> c; double t; };
        std::vector<Grave> graveyard;
    };
}
#endif
