#pragma once
// KieseMusic Vocal Push – HARMONY ENGINE
// Echte KI-Stimmen (RVC v2, ONNX) singen Harmonien zur Leadstimme.
//  * Töne: ohne Sidechain = Oktave der Lead · MIDI-Sidechain = gespielte Akkorde auf die Stimmen verteilt ·
//    Beat-Sidechain = Tonart wird erkannt, pro Stimme Terz/Quinte/Oktave drüber/drunter (leitereigen)
//  * Berechnung läuft in einem eigenen Thread in Stücken von 0,6 s mit Vorlauf; das Plugin meldet die Latenz.
//  * Pitch-/Timing-Humanize: dynamische, sich ständig ändernde Abweichungen pro Stimme; Schleifer der Lead werden
//    je nach Humanize abgeschwächt übernommen.
// Die eigentliche KI-Berechnung steckt hinter ContentModel/VoiceModel (ONNX-Anbindung in KMOrt.*).
#include "KMCreative.h"
#include "KMVoiceComp.h"
#include "KMChords.h"
#include "KMColor.h"
#include <thread>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <memory>
#include <functional>
#include <atomic>
#include <string>

namespace km
{

struct ContentModel
{
    virtual ~ContentModel() = default;
    // wav16k (mono, 16 kHz) -> feats [t x 768] (50 Bilder/s)
    virtual bool run (const float* wav16k, int n, std::vector<float>& feats, int& t) = 0;
};
struct VoiceModel
{
    virtual ~VoiceModel() = default;
    // phone [T x 768], pitch [T], nsff0 [T] (Hz, 0 = stimmlos), rnd [192 x T] -> audio (48 kHz, T*480 Samples)
    virtual bool run (const float* phone, int T, const int64_t* pitch, const float* nsff0, const float* rnd, std::vector<float>& audio) = 0;
};

namespace harmony
{
    constexpr int kVisible = 16;    // sichtbare Plätze: 2 Reihen à 8 (oben Frauen, unten Männer): je 4 normale + 4 Sonderstimmen
    constexpr int kSlots = kVisible;
    // Art der Stimme (aus dem Namen): normal singend oder Flüstern (ohne Tonhöhe)
    enum VoiceKind { vkSing = 0, vkWhisper };
    inline int voiceKind (const std::string& lowerName)
    {
        if (lowerName.find ("whisper") != std::string::npos || lowerName.find ("fluester") != std::string::npos || lowerName.find ("flüster") != std::string::npos) return vkWhisper;
        return vkSing;
    }
    constexpr int kModelSr = 48000, kModelHop = 480, kCvHop = 160;   // 100 Bilder/s
    constexpr int C = 60, K = 16, R = 12, X = 8, KC = 120;           // Stückgröße, Kontext links/rechts, Überblendung, ContentVec-Kontext
    constexpr int A = 52;                                            // Vorausschau der Tonhöhen-Planung (Glides + Verzierungen erkennen)
    enum Mode { modeLead = 0, modeBeat, modeMidi, modeKey };   // modeKey: Tonart selbst gewählt
    enum Interval { ivUnison = 0, ivThirdUp, ivThirdDown, ivFifthUp, ivFifthDown, ivOctUp, ivOctDown, ivCount };

    // deterministisches Rauschen (gleicher Wert für gleiches Bild in überlappenden Fenstern)
    inline uint32_t hash32 (uint32_t a, uint32_t b)
    {
        uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
        h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
        return h;
    }
    inline double hashUni (uint32_t a, uint32_t b) { return (hash32 (a, b) & 0xFFFFFF) / 16777216.0; }   // [0,1)
    inline double hashSigned (uint32_t a, uint32_t b) { return hashUni (a, b) * 2.0 - 1.0; }
    inline double hashGauss (uint32_t a, uint32_t b)
    {
        const double u1 = std::max (1e-9, hashUni (a, b * 2u + 1u)), u2 = hashUni (a ^ 0x5bd1e995u, b * 2u + 7u);
        return std::sqrt (-2.0 * std::log (u1)) * std::cos (2.0 * kPi * u2);
    }
    // glattes Wertrauschen über Bilder (Periode in Bildern), -1..1
    inline double smoothNoise (uint32_t seed, long long frame, double period)
    {
        const double x = (double) frame / period;
        const long long i = (long long) std::floor (x); const double f = x - (double) i;
        auto v = [&] (long long k) { return hashSigned (seed, (uint32_t) (k & 0xFFFFFFFF)); };
        const double a = v (i - 1), b = v (i), c = v (i + 1), d = v (i + 2);
        // Catmull-Rom
        return 0.5 * ((2 * b) + (-a + c) * f + (2 * a - 5 * b + 4 * c - d) * f * f + (-a + 3 * b - 3 * c + d) * f * f * f);
    }

    // Abtastratenwandlung mit gefenstertem Sinc: out[j] = in(start + j*step)
    inline void resample (const float* in, long long nIn, double start, double step, int nOut, float* out)
    {
        constexpr int H = 12;
        const double fc = std::min (1.0, 1.0 / step) * 0.94;
        for (int j = 0; j < nOut; ++j)
        {
            const double t = start + j * step;
            const long long c = (long long) std::floor (t);
            double acc = 0, wsum = 0;
            for (long long k = c - H + 1; k <= c + H; ++k)
            {
                const double x = t - (double) k;
                const double w = 0.42 + 0.5 * std::cos (kPi * x / H) + 0.08 * std::cos (2 * kPi * x / H);   // Blackman
                const double s = std::abs (x) < 1e-9 ? 1.0 : std::sin (kPi * fc * x) / (kPi * fc * x);
                const double g = w * s * fc;
                wsum += g;
                if (k >= 0 && k < nIn) acc += in[k] * g;
            }
            out[j] = (float) (wsum > 1e-9 ? acc / wsum * (1.0) : 0.0);
        }
    }

    inline int coarsePitch (double f0)
    {
        if (f0 <= 0) return 1;
        static const double mn = 1127.0 * std::log (1.0 + 50.0 / 700.0), mx = 1127.0 * std::log (1.0 + 1100.0 / 700.0);
        const double mel = 1127.0 * std::log (1.0 + f0 / 700.0);
        return std::clamp ((int) std::lround ((mel - mn) * 254.0 / (mx - mn) + 1.0), 1, 255);
    }
    // Lautstärke einer Stimme aus dem Level-Regler (Bühne vorne/hinten): gleichmäßig in dB verteilt,
    // ganz hinten sehr leise, Standard (75 %) ca. -4,5 dB, ganz vorne +4 dB
    inline double voiceGain (double x)
    {
        if (x <= 0.0) return 0.0;
        return std::pow (10.0, (-30.0 + 34.0 * std::min (1.0, x)) / 20.0) * std::min (1.0, x / 0.02);
    }
    inline double midiToHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
    inline double hzToMidi (double f) { return 69.0 + 12.0 * std::log2 (f / 440.0); }

    // Tonart aus dem Beat (Krumhansl-Schmuckler)
    struct KeyDetector
    {
        std::array<double, 12> chroma {};
        int tonic = 0; bool minor = false; double confidence = 0;
        void decay (double k) { for (auto& c : chroma) c *= k; }
        void add (const std::array<double, 12>& c) { for (int i = 0; i < 12; ++i) chroma[(size_t) i] += c[(size_t) i]; }
        void estimate()
        {
            static const double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
            static const double mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
            double sum = 0; for (double c : chroma) sum += c;
            if (sum < 1e-9) { confidence = 0; return; }
            double best = -2, second = -2; int bt = 0; bool bm = false;
            for (int m = 0; m < 2; ++m)
                for (int t = 0; t < 12; ++t)
                {
                    const double* p = m ? mnr : maj;
                    double mx = 0, mp = 0; for (int i = 0; i < 12; ++i) { mx += chroma[(size_t) i]; mp += p[i]; } mx /= 12; mp /= 12;
                    double num = 0, dx = 0, dp = 0;
                    for (int i = 0; i < 12; ++i)
                    {
                        const double a = chroma[(size_t) ((i + t) % 12)] - mx, b = p[i] - mp;
                        num += a * b; dx += a * a; dp += b * b;
                    }
                    const double r = num / std::sqrt (dx * dp + 1e-12);
                    if (r > best) { second = best; best = r; bt = t; bm = m == 1; } else if (r > second) second = r;
                }
            tonic = bt; minor = bm; confidence = std::max (0.0, best - second) + std::max (0.0, best);
        }
        // leitereigene Verschiebung um 'steps' Stufen ausgehend von MIDI-Note n
        int diatonic (int n, int steps) const
        {
            static const int majS[7] = { 0, 2, 4, 5, 7, 9, 11 }, minS[7] = { 0, 2, 3, 5, 7, 8, 10 };
            const int* sc = minor ? minS : majS;
            const int rel = ((n - tonic) % 12 + 12) % 12;
            int deg = 0, bestD = 99;
            for (int d = 0; d < 7; ++d) { const int dd = std::abs (sc[d] - rel); const int dist = std::min (dd, 12 - dd); if (dist < bestD) { bestD = dist; deg = d; } }
            const int base = n - rel + sc[deg] + (rel - sc[deg] > 6 ? 12 : (sc[deg] - rel > 6 ? -12 : 0));
            const int target = deg + steps;
            const int oct = (int) std::floor (target / 7.0);
            const int d2 = ((target % 7) + 7) % 7;
            return base - sc[deg] + sc[d2] + 12 * oct;
        }
    };
}

//==============================================================================
// HUMANIZE (nachträglich, ohne Neuberechnung): liefert pro Sample einen Leseversatz für eine fertige Stimme.
//  * Tonhöhe: die Stimme läuft zeitweise minimal schneller/langsamer (wie eine Bandmaschine) -> mal ein paar Cent
//    zu hoch, mal zu tief; weich gleitend, Stärke und Häufigkeit wachsen mit dem Regler, jede Stimme eigener Turnus.
//  * Timing: in Gesangspausen springt der Einsatz auf einen neuen Versatz (mal zu früh, mal zu spät) – nie mitten im Ton.
//  * 0 = exakt, nichts wird verändert.
struct HumanizeReader
{
    void reset (uint32_t seed)
    {
        *this = HumanizeReader();
        rng = seed * 2654435761u + 0x9E3779B9u;
        for (int i = 0; i < 3; ++i) uni();
        ampK = 0.55 + 0.45 * uni(); rateK = 0.7 + 0.6 * uni(); timeK = 0.5 + 0.5 * uni();
    }
    // a: Regler 0..1 · x: Betrag des zuletzt gelesenen Samples dieser Stimme · Ergebnis: Versatz in Samples (+ = später gelesen)
    double next (double a, double fs, float x)
    {
        env += (x > env ? 0.02 : 0.0006) * ((double) x - env);
        const bool silent = env < 0.003;
        quiet = silent ? quiet + 1 : 0;
        if (quiet == (int) (0.04 * fs))
        {   // Pause: Tonhöhen-Drift unhörbar zurücksetzen, neuen Timing-Versatz würfeln
            pOff = 0; cents = cFrom = cTo = 0; ramp = rampLen = 1; hold = 0.3 * fs * uni();
            if (a > 0.0 && uni() < 0.35 + 0.65 * a) tOff = (uni() * 2.0 - 1.0) * 0.07 * fs * a * timeK;       // bis ±70 ms
            else if (a <= 0.0) tOff = 0;
        }
        if (a <= 0.0 && cTo != 0.0 && ramp >= rampLen) { cFrom = cents; cTo = 0; ramp = 0; rampLen = 0.3 * fs; }
        if (ramp < rampLen)
        {
            ramp += 1.0;
            const double t = ramp / rampLen;
            cents = cFrom + (cTo - cFrom) * (0.5 - 0.5 * std::cos (kPi * t));
        }
        else if ((hold -= 1.0) <= 0.0 && a > 0.0)
        {
            cFrom = cents;
            const double amp = 100.0 * a * ampK * (0.35 + 0.65 * uni());           // bis ±100 Cent bei 100 %
            double sgn = uni() < 0.5 ? -1.0 : 1.0;
            const double lim = 0.025 * fs;
            if (pOff > 0.25 * lim) sgn = -1.0; else if (pOff < -0.25 * lim) sgn = 1.0;   // pendelt zurück, Timing läuft nicht weg
            cTo = sgn * amp;
            ramp = 0; rampLen = (0.18 + 0.25 * uni()) * fs;
            hold = (6.0 - 4.8 * a) * rateK * (0.6 + 0.8 * uni()) * fs;
            const double rate = std::abs (std::exp2 (cTo / 1200.0) - 1.0);
            if (rate > 1e-9) hold = std::min (hold, 0.035 * fs / rate);              // starke Abweichung nicht zu lange am Stück
        }
        if (cents != 0.0) pOff += std::exp2 (cents / 1200.0) - 1.0;
        else if (a <= 0.0 && ! silent) pOff *= 0.99995;
        return tOff + pOff;
    }
    double currentCents() const { return cents; }
    float lastValue = 0.0f;           // zuletzt gelesenes Sample (vom Aufrufer gesetzt, für die Pausen-Erkennung)
private:
    double uni() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng & 0xFFFFFF) / 16777216.0; }
    uint32_t rng = 1;
    double ampK = 1, rateK = 1, timeK = 1;
    double cents = 0, cFrom = 0, cTo = 0, ramp = 1, rampLen = 1, hold = 0;
    double pOff = 0, tOff = 0, env = 0;
    int quiet = 0;
};

//==============================================================================
class HarmonyEngine
{
public:
    struct Slot { int kind = 0; bool on = false; float level = 0.8f; float pan = 0.0f; int octave = 0; int interval = harmony::ivThirdUp; int midiNote = 0; int noteMask = 0xFFF; bool wide = false; };   // wide: immer mit breitem Doubler (Stadionchor)   // midiNote: 0 = automatisch, 1..6 = n-te Note von unten · noteMask: erlaubte Töne (Bit 0 = C … Bit 11 = H), nur im Modus TONART
    struct Params
    {
        bool enabled = false;
        int mode = harmony::modeLead;                      // vom Nutzer gewählt: OKTAVE / BEAT / MIDI / TONART
        int keyTonic = 0; bool keyMinor = false;           // für TONART (0 = C … 11 = H)
        float master = 0.8f;
        float compression = 0.0f; // Kompression pro Stimme (VELVET), 0..1
        float feeling = 0.5f;     // Weichheit der Tonwechsel beim Erzeugen (0 = präzise, 0,5 = natürlich, 1 = sehr gefühlvoll)
        float humanize = 0.3f;    // nachträglich: leicht schief + leicht unrhythmisch (pro Stimme eigener Rhythmus)
        std::array<Slot, harmony::kSlots> slot {};
        std::array<bool, harmony::kSlots> female {};      // für die Verteilung der Akkordtöne (Frauen höher)
    };
    struct Status
    {
        std::atomic<int> mode { 0 }, keyTonic { 0 }, chordRoot { -1 }, loadedVoices { 0 }, midiHeld { 0 };
        std::atomic<float> scDb { -100.0f };
        std::atomic<bool> keyKnown { false };
        std::atomic<bool> keyMinor { false }, chordMinor { false }, contentReady { false }, overload { false }, loading { false };
        std::atomic<float> chunkMs { 0 }, cpu { 0 };
        std::array<std::atomic<float>, harmony::kSlots> level {};
        std::array<std::atomic<int>, harmony::kSlots> note {};
        Status() { for (auto& n : note) n = -1; }
    };

    std::function<std::shared_ptr<ContentModel>()> loadContent;
    std::function<std::shared_ptr<VoiceModel> (int slot)> loadVoice;
    Status status;

    ~HarmonyEngine() { stopWorker(); }
    void shutdown() { stopWorker(); }   // Rechen-Thread beenden, bevor der Besitzer abgebaut wird

    void prepare (double sampleRate, int /*maxBlock*/)
    {
        stopWorker();
        fs = sampleRate;
        hop = std::max (1, (int) std::lround (fs / 100.0));
        ringN = (size_t) (24.0 * fs);
        for (auto& r : leadRing) r.assign (ringN, 0.0f);
        monoRing.assign (ringN, 0.0f); scRing.assign (ringN, 0.0f);
        for (auto& r : outRing) r.assign (ringN, 0.0f);
        frameN = (size_t) (ringN / (size_t) hop) + 4;
        midiRing.assign (frameN, {}); f0Raw.assign (frameN, 0.0f); f0Clean.assign (frameN, 0.0f); eDb.assign (frameN, -120.0f);
        for (auto& a : assigned) a.assign (frameN, -1);
        for (auto& a : noteOut) a.assign (frameN, (int16_t) -1);
        tracker.prepare (fs);
        la = tracker.lookaheadSamples();
        margin = (int) (0.12 * fs);   // Platz für Timing-Humanize (±70 ms + Drift)
        latency = (2 * harmony::C + harmony::A) * hop + la + margin;   // ein ganzes Stück Rechenzeit als Puffer
        writePos = 0; chunkDone = 0; nextChunk = -1; trackPos = 0; active = false;
        // Pegel-Ausgleich der Lead für die Engine (gegen "Löcher" bei leisen Stellen)
        lvAtt = 1.0 - std::exp (-1.0 / (0.01 * fs)); lvRel = 1.0 - std::exp (-1.0 / (0.50 * fs));
        lvSm = 1.0 - std::exp (-16.0 / (0.15 * fs)); lvSmDown = 1.0 - std::exp (-16.0 / (0.012 * fs)); lvLongC = 1.0 - std::exp (-16.0 / (10.0 * fs)); lvUpC = 1.0 - std::exp (-16.0 / (1.0 * fs));
        lvEnv = 0.0; lvGainDb = 0.0; lvTargetDb = 0.0; lvLong = -100.0; lvCnt = 0;
        for (auto& s : slotRt) s = SlotRt();
        for (int i = 0; i < harmony::kSlots; ++i) slotRt[(size_t) i].hum.reset (7001u + (uint32_t) i);
        for (auto& d : wideDbl) d.prepare (fs);
        for (auto& c : vcomp) c.prepare (fs);
        noteRing.assign (frameN, -1000); changeRing.assign (frameN, 0); chordRing.assign (frameN, -1);
        chDecider.reset();
        envDelayed = 0; heldN = 0;
        startWorker();
    }

    int latencySamples() const { return active ? latency : 0; }
    bool isActive() const { return active; }
    void setParams (const Params& p) { std::lock_guard<std::mutex> lk (paramMx); prm = p; paramsDirty = true; }
    void setNonRealtime (bool b) { offline = b; }
    void setFrameBase (long long fb) { frameBase = fb; }
    void setExternalChords (const std::vector<int16_t>* c) { extChords = c; }   // nur offline (ARA)
    std::function<void (int slot, long long frame, int midiNote)> onTarget;   // gesungener Ton pro Bild (100/s)

    // Ton auf einen erlaubten Ton schieben (abgeschaltete Töne werden nicht gesungen)
    static int snapToMask (int t, int leadNote, int mask)
    {
        mask &= 0xFFF;
        if (mask == 0xFFF || mask == 0) return t;
        auto ok = [mask] (int n) { return ((mask >> (((n % 12) + 12) % 12)) & 1) != 0; };
        if (ok (t)) return t;
        for (int d = 1; d <= 6; ++d)
        {
            const bool up = ok (t + d), dn = ok (t - d);
            if (up && dn) return std::abs (t + d - leadNote) >= std::abs (t - d - leadNote) ? t + d : t - d;   // Abstand zur Lead eher halten
            if (up) return t + d;
            if (dn) return t - d;
        }
        return t;
    }
    // Harmonie-Ton auf den nächsten Akkordton legen (Richtung zur Lead bleibt: drüber bleibt drüber)
    static int snapToChord (int t, int leadNote, int chord, int dir)
    {
        if (chord < 0) return t;
        const int root = chord / 2; const bool mi = (chord & 1) != 0;
        const int pcs[3] = { root, (root + (mi ? 3 : 4)) % 12, (root + 7) % 12 };
        auto isChord = [&] (int n) { const int pc = ((n % 12) + 12) % 12; return pc == pcs[0] || pc == pcs[1] || pc == pcs[2]; };
        const int lpc = ((leadNote % 12) + 12) % 12;
        int best = t, bestD = 99;
        for (int d = -6; d <= 6; ++d)
        {
            const int n = t + d;
            if (! isChord (n)) continue;
            if (dir > 0 && n <= leadNote) continue;
            if (dir < 0 && n >= leadNote) continue;
            const int pen = (((n % 12) + 12) % 12) == lpc ? 3 : 0;      // nicht denselben Ton wie die Lead (nur Oktave)
            const int dd = std::abs (d) + pen;
            if (dd < bestD) { bestD = dd; best = n; }
        }
        return best;
    }
    // für Fortsetzen einer Offline-Berechnung (gleiches Rauschen)
    void requestReload() { reloadRequested = true; cv.notify_all(); }   // Modelle neu laden (z. B. GPU/CPU gewechselt)

    // MIDI für den nächsten Block (vor process aufrufen)
    void midiNote (int note, bool on)
    {
        if (on) { for (int i = 0; i < heldN; ++i) if (held[(size_t) i] == note) return; if (heldN < 12) held[(size_t) heldN++] = (uint8_t) note; }
        else { for (int i = 0; i < heldN; ++i) if (held[(size_t) i] == note) { held[(size_t) i] = held[(size_t) --heldN]; break; } }
    }
    void allNotesOff() { heldN = 0; }

    // l/r: Leadstimme (wird um die Latenz verzögert zurückgeschrieben), hl/hr: Harmonien (gleiche Zeitachse)
    // slotOut (optional): pro Stimme das rohe Signal (mit Timing-Humanize, ohne Pegel/Panorama) – für die ARA-Hintergrundberechnung
    void process (float* l, float* r, int numCh, int n, const float* scL, const float* scR, float* hl, float* hr, float* const* slotOut = nullptr)
    {
        Params p; { std::lock_guard<std::mutex> lk (paramMx); p = prm; }
        {   // Anzeige: kommt etwas im Sidechain / per MIDI an?
            float pk = 0; if (scL) for (int i = 0; i < n; ++i) pk = std::max (pk, std::abs (scR ? 0.5f * (scL[i] + scR[i]) : scL[i]));
            const float db = pk > 1e-6f ? 20.0f * std::log10 (pk) : -100.0f;
            status.scDb = std::max (db, status.scDb.load() - 1.5f);
            status.midiHeld = heldN;
        }
        bool anyOn = false; for (auto& s : p.slot) anyOn = anyOn || s.on;
        const bool want = p.enabled && anyOn && loadContent != nullptr;
        if (want != active)
        {
            active = want;
            if (active) { nextChunk = -1; restartRequested = true; }
            cv.notify_all();
        }
        if (! active)
        {
            for (int i = 0; i < n; ++i) { hl[i] = hr[i] = 0.0f; }
            if (slotOut != nullptr) for (int s = 0; s < harmony::kSlots; ++s) if (slotOut[s] != nullptr) std::fill (slotOut[s], slotOut[s] + n, 0.0f);
            // Ringe trotzdem füttern, damit beim Einschalten Vorlauf da ist
            for (int i = 0; i < n; ++i) pushInput (l[i], numCh > 1 ? r[i] : l[i], scL ? (scR ? 0.5f * (scL[i] + scR[i]) : scL[i]) : 0.0f);
            return;
        }
        // Offline-Export: auf die Berechnung warten, damit nichts fehlt
        if (offline)
        {
            const long long need = writePos + n - latency + margin;
            std::unique_lock<std::mutex> lk (doneMx);
            doneCv.wait_for (lk, std::chrono::seconds (30), [&] { return chunkDone.load() * hop >= need || ! workerRun; });
        }
        const long long ready = chunkDone.load() * hop;
        bool under = false;
        for (int i = 0; i < n; ++i)
        {
            pushInput (l[i], numCh > 1 ? r[i] : l[i], scL ? (scR ? 0.5f * (scL[i] + scR[i]) : scL[i]) : 0.0f);
            const long long rp = writePos - 1 - latency;
            // verzögerte Leadstimme
            const size_t ri = (size_t) ((rp % (long long) ringN + (long long) ringN) % (long long) ringN);
            const float dl = rp >= 0 ? leadRing[0][ri] : 0.0f, dr = rp >= 0 ? leadRing[1][ri] : 0.0f;
            l[i] = dl; if (numCh > 1) r[i] = dr;
            double sl = 0, sr = 0;
            for (int s = 0; s < harmony::kSlots; ++s)
            {
                auto& rt = slotRt[(size_t) s]; const auto& sp = p.slot[(size_t) s];
                rt.lvl += 0.0008 * ((sp.on ? harmony::voiceGain (sp.level) : 0.0) - rt.lvl);
                rt.pan += 0.0008 * ((double) sp.pan - rt.pan);
                if (rt.lvl < 1e-5 && slotOut == nullptr) continue;
                // HUMANIZE: Leseversatz (leicht schief / leicht unrhythmisch), bruchteilgenau gelesen
                const double off = slotOut != nullptr ? 0.0 : rt.hum.next (p.humanize, fs, std::abs (rt.lastV));
                const double pos = (double) rp + off;
                const long long i0 = (long long) std::floor (pos);
                const float frac = (float) (pos - (double) i0);
                float v = 0.0f;
                if (i0 >= 0 && i0 + 1 < ready)
                {
                    const float a0 = outRing[(size_t) s][(size_t) (i0 % (long long) ringN)], a1 = outRing[(size_t) s][(size_t) ((i0 + 1) % (long long) ringN)];
                    v = a0 + frac * (a1 - a0);
                }
                else if (i0 + 1 >= ready && sp.on && status.contentReady.load() && status.loadedVoices.load() > 0 && ! status.loading.load()) under = true;
                rt.lastV = v;
                if (slotOut != nullptr) { slotOut[s][i] = sp.on ? v : 0.0f; continue; }
                {   // Kompression pro Stimme (vor Pegel/Panorama): mit dem Signal 20 ms voraus füttern
                    auto& vc = vcomp[(size_t) s];
                    const double pf = pos + vc.lookahead(); const long long j0 = (long long) std::floor (pf);
                    float vf = v;
                    if (j0 >= 0 && j0 + 1 < ready)
                    {
                        const float b0 = outRing[(size_t) s][(size_t) (j0 % (long long) ringN)], b1 = outRing[(size_t) s][(size_t) ((j0 + 1) % (long long) ringN)];
                        vf = b0 + (float) (pf - (double) j0) * (b1 - b0);
                    }
                    v = vc.process (vf, p.compression);
                }
                const double ang = (rt.pan * 0.5 + 0.5) * kPi * 0.5;
                const double g = rt.lvl * p.master;
                double vl = v * g * std::cos (ang) * 1.4142, vr = v * g * std::sin (ang) * 1.4142;
                if (sp.wide) wideDbl[(size_t) s].process (vl, vr, 2, 1.0);       // Stadionchor: immer richtig breit
                sl += vl; sr += vr;
            }
            hl[i] = (float) sl; hr[i] = (float) sr;
        }
        if (under) underruns++;
        if (status.mode.load() == harmony::modeBeat)
        {   // Anzeige: Akkord genau an der Stelle, die gerade zu hören ist
            const long long pf = (writePos - 1 - latency) / hop;
            const int c = pf >= 0 ? chordAt (pf) : -1;
            status.chordRoot = c >= 0 ? c / 2 : -1; status.chordMinor = c >= 0 && (c & 1) != 0;
        }
        status.overload = underruns > 3;
        {   // Live-Anzeige: welcher Ton wird gerade (an der Abspielposition) gesungen
            const long long rp = writePos - 1 - latency;
            for (int s = 0; s < harmony::kSlots; ++s)
                status.note[(size_t) s] = (rp >= 0 && rp < ready && p.slot[(size_t) s].on) ? (int) noteOut[(size_t) s][(size_t) ((rp / hop) % (long long) frameN)] : -1;
        }
        if (blockCount++ % 64 == 0 && underruns > 0) underruns--;
        cv.notify_all();
    }

private:
    struct SlotRt { double lvl = 0, pan = 0; float lastV = 0; HumanizeReader hum; };
    struct SlotWk
    {
        std::shared_ptr<VoiceModel> model;
        std::vector<float> tail, tail48; double gain = -1, gApplied = -1; int lastNote = -1000; uint32_t noteCounter = 0; double noteOff = 0;
        bool wasOn = false;
        std::chrono::steady_clock::time_point retryAt {};
    };
    struct MidiFrame { std::array<uint8_t, 12> n {}; uint8_t count = 0; };

    void pushInput (float l, float r, float sc)
    {
        const size_t wi = (size_t) (writePos % (long long) ringN);
        leadRing[0][wi] = l; leadRing[1][wi] = r; scRing[wi] = sc;
        {   // Engine bekommt die Lead im Pegel ausgeglichen: leise Stellen werden angehoben (max. +18 dB),
            // Lautstärke im Mittel bleibt gleich -> Tonhöhen-Erkennung und KI-Stimme arbeiten immer mit gut hörbarem Material
            const double m = 0.5 * (l + r);
            const double pw = m * m;
            lvEnv += (pw > lvEnv ? lvAtt : lvRel) * (pw - lvEnv);
            if (++lvCnt >= 16)
            {
                lvCnt = 0;
                const double eDbv = 10.0 * std::log10 (lvEnv + 1e-12);
                // Bezug = Lautstärke der lauten Phrasen (steigt schnell, fällt langsam)
                if (eDbv > -50.0) lvLong = lvLong < -90.0 ? eDbv : lvLong + (eDbv > lvLong ? lvUpC : lvLongC) * (eDbv - lvLong);
                // nur beim Singen nachregeln (Pausen/Hallfahnen: Verstärkung halten), nur anheben, nie absenken
                if (lvLong > -90.0 && eDbv > lvLong - 30.0) lvTargetDb = std::clamp (lvLong - eDbv, 0.0, 18.0);
                lvGainDb += (lvTargetDb < lvGainDb ? lvSmDown : lvSm) * (lvTargetDb - lvGainDb);   // laute Einsätze sofort zurücknehmen
            }
            monoRing[wi] = (float) (m * std::pow (10.0, lvGainDb / 20.0));
        }
        if (writePos % hop == 0)
        {
            auto& mf = midiRing[(size_t) ((writePos / hop) % (long long) frameN)];
            mf.count = (uint8_t) heldN;
            for (int i = 0; i < heldN; ++i) mf.n[(size_t) i] = held[(size_t) i];
        }
        ++writePos;
    }

    void startWorker()
    {
        workerRun = true;
        worker = std::thread ([this] { workerLoop(); });
    }
    void stopWorker()
    {
        if (! worker.joinable()) return;
        workerRun = false; cv.notify_all(); doneCv.notify_all();
        worker.join();
    }

    void workerLoop()
    {
        while (workerRun)
        {
            {
                std::unique_lock<std::mutex> lk (cvMx);
                cv.wait_for (lk, std::chrono::milliseconds (8));
            }
            if (! workerRun) break;
            if (reloadRequested.exchange (false))
            {
                content.reset(); status.contentReady = false; retryAt = {};
                for (auto& w : wk) { w.model.reset(); w.tail.clear(); w.gain = -1; w.retryAt = {}; }
                status.loadedVoices = 0; nextChunk = -1;
            }
            if (! active) { continue; }
            Params p; { std::lock_guard<std::mutex> lk (paramMx); p = prm; }
            // Modelle laden / freigeben
            if (! content && loadContent && std::chrono::steady_clock::now() > retryAt) { status.loading = true; content = loadContent(); status.contentReady = content != nullptr; if (! content) retryAt = std::chrono::steady_clock::now() + std::chrono::seconds (3); status.loading = false; }
            if (! content) continue;
            int loaded = 0;
            for (int s = 0; s < harmony::kSlots; ++s)
            {
                auto& w = wk[(size_t) s];
                if (p.slot[(size_t) s].on && ! w.model && loadVoice && std::chrono::steady_clock::now() > w.retryAt)
                {   // Stimmen nacheinander mit kurzer Pause laden (keine Lastspitze, wenn viele Stimmen gleichzeitig eingeschaltet werden)
                    status.loading = true; w.model = loadVoice (s); status.loading = false;
                    if (! w.model) w.retryAt = std::chrono::steady_clock::now() + std::chrono::seconds (3);
                    else std::this_thread::sleep_for (std::chrono::milliseconds (150));
                    if (! workerRun) break;
                }
                if (! p.slot[(size_t) s].on && w.model) { w.model.reset(); w.tail.clear(); w.gain = -1; }
                if (w.model) ++loaded;
            }
            status.loadedVoices = loaded;

            const long long wp = writePos.load();
            if (restartRequested.exchange (false) || nextChunk < 0)
            {
                nextChunk = offline.load() ? 0LL : std::max (0LL, wp / hop - 2);   // offline: immer gleiches Raster
                trackPos = std::max (0LL, nextChunk * hop - (long long) (0.5 * fs));
                tracker.reset();
                chunkDone = nextChunk;
                for (auto& w : wk) { w.tail.clear(); }
                resetPlanner (nextChunk);
            }
            // zu weit zurück (Rechner zu langsam)? -> aufholen
            const long long newest = (wp - la) / hop - harmony::A - harmony::C;
            if (newest - nextChunk > 3 * harmony::C) { nextChunk = newest; chunkDone = nextChunk; for (auto& w : wk) w.tail.clear(); resetPlanner (nextChunk); }
            while (workerRun && active && (writePos.load() - la) / hop - harmony::A >= nextChunk + harmony::C)
            {
                const auto t0 = std::chrono::steady_clock::now();
                processChunk (nextChunk, *content, p);
                nextChunk += harmony::C;
                chunkDone = nextChunk;
                doneCv.notify_all();
                const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
                status.chunkMs = (float) ms;
                status.cpu = (float) (ms / (harmony::C * 10.0));
            }
        }
    }

    float ringAt (const std::vector<float>& rg, long long i) const { return i < 0 ? 0.0f : rg[(size_t) (i % (long long) ringN)]; }

    void analyseUpTo (long long frameEnd)
    {
        const long long target = frameEnd * hop + la;
        while (trackPos < target && trackPos < writePos.load())
        {
            tracker.push (ringAt (monoRing, trackPos));
            const long long c = trackPos - la;
            if (c >= 0 && c % hop == 0)
            {
                const long long f = c / hop;
                f0Raw[(size_t) (f % (long long) frameN)] = tracker.voiced ? (float) tracker.f0 : 0.0f;
                double e = 0; for (int k = 0; k < hop; ++k) { const double v = ringAt (monoRing, c + k); e += v * v; }
                eDb[(size_t) (f % (long long) frameN)] = (float) (10.0 * std::log10 (e / hop + 1e-12));
            }
            ++trackPos;
        }
    }
    float fr (const std::vector<float>& v, long long f) const { return f < 0 ? 0.0f : v[(size_t) (f % (long long) frameN)]; }
    float& frw (std::vector<float>& v, long long f) { return v[(size_t) (f % (long long) frameN)]; }

    // Tonhöhe bereinigen: Hallfahnen weg, Oktavausreißer falten, glätten, kurze Lücken überbrücken
    void cleanF0 (long long a, long long b, long long writeFrom)
    {
        if (b <= a) return;
        std::vector<double> lf ((size_t) (b - a), 0.0);
        for (long long f = a; f < b; ++f)
        {
            float ref = -120; for (long long k = f - 150; k <= std::min (b - 1, f + 8); k += 3) ref = std::max (ref, fr (eDb, k));
            const float e = fr (eDb, f), v = fr (f0Raw, f);
            lf[(size_t) (f - a)] = (v > 0 && e > -50.0f && e > ref - 30.0f) ? std::log2 (v) : 0.0;
        }
        const int n = (int) lf.size();
        std::vector<double> o = lf;
        for (int i = 0; i < n; ++i)
        {
            if (lf[(size_t) i] <= 0) continue;
            double w[31]; int m = 0;
            for (int k = std::max (0, i - 15); k <= std::min (n - 1, i + 15); ++k) if (lf[(size_t) k] > 0) w[m++] = lf[(size_t) k];
            if (m > 4) { std::nth_element (w, w + m / 2, w + m); const double d = lf[(size_t) i] - w[m / 2]; if (d > 0.75) o[(size_t) i] -= 1; else if (d < -0.75) o[(size_t) i] += 1; }
        }
        lf = o;
        for (int i = 0; i < n; ++i)
        {
            if (lf[(size_t) i] <= 0) continue;
            double w[5]; int m = 0;
            for (int k = std::max (0, i - 2); k <= std::min (n - 1, i + 2); ++k) if (lf[(size_t) k] > 0) w[m++] = lf[(size_t) k];
            std::sort (w, w + m); o[(size_t) i] = w[m / 2];
        }
        for (int i = 0; i < n;)
        {
            if (o[(size_t) i] > 0) { ++i; continue; }
            int j = i; while (j < n && o[(size_t) j] <= 0) ++j;
            float emax = -120; for (int k = i; k < j; ++k) emax = std::max (emax, fr (eDb, a + k));
            if (i > 0 && j < n && j - i <= 8 && emax > -50.0f)
                for (int k = i; k < j; ++k) o[(size_t) k] = o[(size_t) i - 1] + (o[(size_t) j] - o[(size_t) i - 1]) * (k - i + 1) / (double) (j - i + 1);
            i = j;
        }
        // Ton-Anfang und -Ende verlängern, solange die Lead hörbar ist: die Harmonie setzt mit der Lead ein und hört mit ihr auf
        // (sonst beginnt sie 20–40 ms zu spät und klingt wie hart abgeschnitten)
        {
            std::vector<double> ext = o;
            for (int i = 1; i < n; ++i)
                if (o[(size_t) i] > 0 && o[(size_t) i - 1] <= 0)
                    for (int k = 1; k <= 3 && i - k >= 0 && ext[(size_t) (i - k)] <= 0 && fr (eDb, a + i - k) > -48.0f; ++k) ext[(size_t) (i - k)] = o[(size_t) i];
            for (int i = 0; i + 1 < n; ++i)
                if (o[(size_t) i] > 0 && o[(size_t) i + 1] <= 0)
                    for (int k = 1; k <= 4 && i + k < n && ext[(size_t) (i + k)] <= 0 && fr (eDb, a + i + k) > -48.0f; ++k) ext[(size_t) (i + k)] = o[(size_t) i];
            o = ext;
        }
        for (long long f = std::max (std::max (a, writeFrom), 0LL); f < b; ++f) frw (f0Clean, f) = o[(size_t) (f - a)] > 0 ? (float) std::exp2 (o[(size_t) (f - a)]) : 0.0f;
    }

    //--------------------------------------------------------------------------
    // Tonhöhen-Planung: welcher Ton wird gerade gesungen? (stabiler Ton, nicht mitten im Glide umschalten)
    // Ergebnis pro Bild in noteRing, Tonwechsel (Mitte des Übergangs der Lead) in changeRing.
    void resetPlanner (long long from)
    {
        plannedTo = from; cleanedTo = from; plCur = -1000; plCand = -1000; plCnt = 0; plStart = from;
        std::fill (noteRing.begin(), noteRing.end(), -1000); std::fill (changeRing.begin(), changeRing.end(), (uint8_t) 0);
    }
    double semisAt (long long f) const { const float v = fr (f0Clean, f); return v > 0 ? harmony::hzToMidi (v) : -1.0; }
    void planUpTo (long long end)
    {
        for (long long f = plannedTo; f < end; ++f)
        {
            const size_t fi = (size_t) (f % (long long) frameN);
            changeRing[fi] = 0;
            if (semisAt (f) < 0) { plCand = -1000; plCnt = 0; noteRing[fi] = plCur; continue; }
            double w[7]; int m = 0;
            for (long long k = f - 3; k <= f + 3; ++k) { const double q = semisAt (k); if (q > 0) w[m++] = q; }
            std::nth_element (w, w + m / 2, w + m);
            const double sm = w[m / 2];
            const int r = (int) std::lround (sm);
            if (plCur == -1000) plCur = r;
            if (std::abs (sm - plCur) > 0.6)
            {
                if (plCand == r) ++plCnt; else { plCand = r; plCnt = 1; plStart = f; }
                if (plCnt >= 4)
                {
                    plCur = r;
                    for (long long k = plStart; k <= f; ++k) noteRing[(size_t) (k % (long long) frameN)] = r;
                    // Phrasenanfang = sofort richtig; mitten in der Phrase = weicher Übergang
                    if (semisAt (plStart - 1) > 0) changeRing[(size_t) (plStart % (long long) frameN)] = 1;
                    plCand = -1000; plCnt = 0;
                }
            }
            else { plCand = -1000; plCnt = 0; }
            noteRing[fi] = plCur;
        }
        plannedTo = std::max (plannedTo, end);
    }
    int noteAt (long long f) const { return f < 0 ? -1000 : noteRing[(size_t) (f % (long long) frameN)]; }
    bool changeAt (long long f) const { return f >= 0 && changeRing[(size_t) (f % (long long) frameN)] != 0; }

    void processChunk (long long s, ContentModel& content, const Params& p)
    {
        using namespace harmony;
        const long long w0 = s - K, w1 = s + C + R; const int W = (int) (w1 - w0);
        const long long cleanEnd = s + C + A - 16;
        analyseUpTo (s + C + A);
        cleanF0 (cleanedTo - 30, cleanEnd, cleanedTo);
        cleanedTo = std::max (cleanedTo, cleanEnd);
        planUpTo (cleanEnd - 3);

        // ContentVec (einmal für alle Stimmen)
        const long long c0 = s - KC;
        const int n16 = (int) ((w1 - c0) * kCvHop);
        wav16.resize ((size_t) n16);
        {
            // Lead aus dem Ring holen (mit Rand für den Sinc-Kernel)
            const long long a0 = c0 * hop - 32, a1 = w1 * hop + 32;
            seg.resize ((size_t) (a1 - a0));
            for (long long k = a0; k < a1; ++k) seg[(size_t) (k - a0)] = ringAt (monoRing, k);
            resample (seg.data(), (long long) seg.size(), 32.0, fs / 16000.0, n16, wav16.data());
        }
        int t50 = 0;
        if (! content.run (wav16.data(), n16, feats, t50) || t50 <= 0) return;
        phone.assign ((size_t) W * 768, 0.0f);
        for (int f = 0; f < W; ++f)
        {
            const int src = std::clamp ((int) ((f + (w0 - c0)) / 2), 0, t50 - 1);
            std::memcpy (&phone[(size_t) f * 768], &feats[(size_t) src * 768], 768 * sizeof (float));
        }

        // Modus: vom Nutzer gewählt
        const int mode = std::clamp (p.mode, (int) modeLead, (int) modeKey);
        manualKey.tonic = ((p.keyTonic % 12) + 12) % 12; manualKey.minor = p.keyMinor;
        status.mode = mode;
        if (mode == modeBeat) { if (extChords != nullptr) useExternalChords (s); else updateKey (s); }
        // Akkordtöne verteilen (MIDI): feste Zuordnung (n-te Note von unten) oder automatisch auf die übrigen Stimmen
        std::vector<int> autoOrder;
        for (int sl = 0; sl < kSlots; ++sl) if (p.slot[(size_t) sl].on && p.slot[(size_t) sl].kind == vkSing && p.slot[(size_t) sl].midiNote == 0) autoOrder.push_back (sl);
        std::stable_sort (autoOrder.begin(), autoOrder.end(), [&] (int a, int b) { return (int) p.female[(size_t) a] < (int) p.female[(size_t) b]; });   // Männer unten
        for (long long f = s; f < w1; ++f)
        {
            const auto& mf = midiRing[(size_t) (f % (long long) frameN)];
            int notes[12]; const int m = mf.count; for (int i = 0; i < m; ++i) notes[i] = mf.n[(size_t) i];
            std::sort (notes, notes + m);
            const size_t fi = (size_t) (f % (long long) frameN);
            for (int sl = 0; sl < kSlots; ++sl)
            {
                const int k = p.slot[(size_t) sl].midiNote;
                if (k > 0) assigned[(size_t) sl][fi] = k <= m ? notes[k - 1] : -1;
            }
            const int nv = (int) autoOrder.size();
            for (int i = 0; i < nv; ++i)
            {
                int note = -1;
                if (m > 0)
                {
                    if (m >= nv) note = notes[nv == 1 ? m - 1 : (int) std::lround (i * (m - 1) / (double) std::max (1, nv - 1))];
                    else note = notes[std::min (m - 1, i * m / nv)];
                }
                assigned[(size_t) autoOrder[(size_t) i]][fi] = note;
            }
        }

        // FEELING: wie weich gleiten die Harmonien zwischen den Tönen
        const double fe = std::clamp ((double) p.feeling, 0.0, 1.0);
        const int gh = std::max (2, (int) std::lround ((6.0 + 18.0 * fe) * 0.5));     // halbe Glide-Länge in Bildern (30–120 ms)
        const int minDur = 4 + (int) std::lround (8.0 * fe);                            // kürzere Töne = Verzierung, wird nicht mitgesungen (40–120 ms)
        const double leadFollow = 0.1 + 0.9 * (1.0 - fe) * (1.0 - fe);                // wie stark die Schlenker der Lead durchklingen (Mitte ca. 1/3)
        // Haupttöne der Lead (Verzierungen/Läufe vereinfacht), für das Fenster plus Glide-Rand
        const long long m0 = w0 - gh - 1, m1 = w1 + gh + 1;
        mainLine.assign ((size_t) (m1 - m0), -1000);
        for (long long f = m0; f < m1; ++f)
        {
            long long q = f; int n = noteAt (q);
            for (int guard = 0; guard < 6 && n != -1000; ++guard)
            {
                long long a = q; while (a > q - 80 && noteAt (a - 1) == n) --a;
                long long b = q; while (b < q + minDur && noteAt (b + 1) == n) ++b;
                const bool shortSeg = (b - a + 1) < minDur && noteAt (b + 1) != n && noteAt (b + 1) != -1000;
                if (! shortSeg || semisAt (a - 1) < 0 || noteAt (a - 1) == -1000) break;   // Phrasenanfang: Ton bleibt
                q = a - 1; n = noteAt (q);                                                  // Verzierung -> vorheriger Ton
            }
            mainLine[(size_t) (f - m0)] = n;
        }
        auto mainAt = [&] (long long f) { return (f >= m0 && f < m1) ? mainLine[(size_t) (f - m0)] : noteAt (f); };
        const double sigma = std::min (4.0, 13.3 / (10.0 - 7.0 * fe));                // Glättung der Lead-Kurve (Bilder)
        const double vibKeep = 1.0 - 0.8 * fe;                                          // wie viel vom schnellen Zittern bleibt
        const double scoopMax = 0.7 * fe;                                               // Einschleifen am Toneinsatz (Halbtöne)
        // geglättete Lead-Kurve (Gauss, nur gesungene Bilder)
        leadSm.assign ((size_t) W, -1.0);
        {
            const int rad = (int) std::ceil (3.0 * sigma);
            for (int f = 0; f < W; ++f)
            {
                const long long af = w0 + f;
                if (semisAt (af) < 0) continue;
                double sw = 0, sv = 0;
                for (int k = -rad; k <= rad; ++k) { const double q = semisAt (af + k); if (q < 0) continue; const double wgt = std::exp (-0.5 * k * k / (sigma * sigma)); sw += wgt; sv += wgt * q; }
                leadSm[(size_t) f] = sw > 0 ? sv / sw : semisAt (af);
            }
        }
        int midiChord = -1; bool midiMinor = false;
        { const auto& mf = midiRing[(size_t) ((s + C / 2) % (long long) frameN)]; if (mf.count >= 3) chordFromNotes (mf, midiChord, midiMinor); }
        if (mode == modeMidi) { status.chordRoot = midiChord; status.chordMinor = midiMinor; }

        double leadRms = 0; int leadN = 0;
        for (long long k = s * hop; k < (s + C) * hop; k += 2) { const double v = ringAt (monoRing, k); if (std::abs (v) > 1e-3) { leadRms += v * v; ++leadN; } }
        leadRms = leadN > 0 ? std::sqrt (leadRms / leadN) : 0.0;

        // v20.7: erst für alle Stimmen die Tonhöhen vorbereiten, dann die KI-Modelle GLEICHZEITIG rechnen lassen
        // (jede Stimme mit wenigen Kernen -> viel schneller als nacheinander, ohne Lastspitze beim Laden)
        std::array<char, kSlots> act {}, okRun {};
        for (int sl = 0; sl < kSlots; ++sl)
        {
            auto& w = wk[(size_t) sl];
            if (! w.model || ! p.slot[(size_t) sl].on) { w.wasOn = false; continue; }
            const auto& sp = p.slot[(size_t) sl];
            pitchS[(size_t) sl].resize ((size_t) W); f0S[(size_t) sl].resize ((size_t) W); rndS[(size_t) sl].resize ((size_t) 192 * W);
            lvS[(size_t) sl].assign ((size_t) W, 0);
            for (int f = 0; f < W; ++f)
            {
                const long long af = w0 + f;
                const float lv = fr (f0Clean, af);
                double target = -1;
                lvS[(size_t) sl][(size_t) f] = lv > 0 ? 1 : 0;
                if (lv > 0 && sp.kind == vkWhisper) goto done;              // Flüstern: nie eine Tonhöhe, nur die Aussprache
                if (lv > 0)
                {
                    const double lm = hzToMidi (lv);
                    const double sm = leadSm[(size_t) f] > 0 ? leadSm[(size_t) f] : lm;
                    const double contour = sm + (lm - sm) * vibKeep;                // Lead-Kurve, schnelles Zittern weicher
                    const int nl = noteAt (af) != -1000 ? noteAt (af) : (int) std::lround (lm);
                    // Intervall zur Lead für einen Ton
                    auto intervalFor = [&] (int note, long long atF) -> double
                    {
                        if (mode == modeBeat || mode == modeKey)
                        {
                            static const int steps[ivCount] = { 0, 2, -2, 4, -4, 7, -7 };
                            const int st = steps[std::clamp (sp.interval, 0, ivCount - 1)];
                            int t = (mode == modeKey ? manualKey : key).diatonic (note, st);
                            if (mode == modeKey) t = snapToMask (t, note, sp.noteMask);
                            // BEAT: im gerade gespielten Akkord bleiben (Terzen/Quinten auf Akkordtöne)
                            if (mode == modeBeat && st != 0 && std::abs (st) != 7) t = snapToChord (t, note, chordAt (atF), st > 0 ? 1 : -1);
                            return t - note;
                        }
                        return 12.0 * sp.octave;
                    };
                    if (mode == modeMidi)
                    {
                        auto asg = [&] (long long q) { return q < 0 ? -1 : assigned[(size_t) sl][(size_t) (q % (long long) frameN)]; };
                        const int an = asg (af);
                        if (an < 0) { target = -1; goto done; }
                        double base = an;
                        for (long long c = af - gh + 1; c <= af + gh; ++c)          // weicher Wechsel zwischen MIDI-Noten
                            if (asg (c) >= 0 && asg (c - 1) >= 0 && asg (c) != asg (c - 1))
                            {
                                const double t = (double) (af - (c - gh)) / (2.0 * gh);
                                base = asg (c - 1) + (asg (c) - asg (c - 1)) * (0.5 - 0.5 * std::cos (kPi * std::clamp (t, 0.0, 1.0)));
                                break;
                            }
                        target = base + 12 * sp.octave + (contour - nl);
                    }
                    else
                    {
                        // Harmonie-Ton = Hauptton der Lead + passendes Intervall; Wechsel gleiten weich (mittig zum Tonwechsel),
                        // dazu klingen die Schlenker der Lead je nach FEELING mehr oder weniger durch
                        const int mn = mainAt (af) != -1000 ? mainAt (af) : nl;
                        auto harmNote = [&] (int n, long long atF) { return n + intervalFor (n, atF); };
                        double hn = harmNote (mn, af), ln = mn;      // Harmonie-Ton und (geglätteter) Hauptton der Lead
                        bool blended = false;
                        for (long long c = af - gh + 1; c <= af + gh; ++c)
                        {
                            const int a = mainAt (c - 1), b = mainAt (c);
                            if (a != b && a != -1000 && b != -1000 && semisAt (c - 1) > 0)
                            {
                                const double t = (double) (af - (c - gh)) / (2.0 * gh);
                                const double g = 0.5 - 0.5 * std::cos (kPi * std::clamp (t, 0.0, 1.0));
                                hn = harmNote (a, af) + (harmNote (b, af) - harmNote (a, af)) * g;
                                ln = a + (b - a) * g;
                                blended = true;
                                break;
                            }
                        }
                        if (! blended && mode == modeBeat)
                        {   // Akkordwechsel bei gehaltenem Ton: Harmonie gleitet weich in den neuen Akkordton
                            for (long long c = af - gh + 1; c <= af + gh; ++c)
                                if (chordAt (c) != chordAt (c - 1))
                                {
                                    const double t = (double) (af - (c - gh)) / (2.0 * gh);
                                    const double g = 0.5 - 0.5 * std::cos (kPi * std::clamp (t, 0.0, 1.0));
                                    const double ha = harmNote (mn, c - 1), hb = harmNote (mn, c);
                                    hn = ha + (hb - ha) * g;
                                    break;
                                }
                        }
                        const double dev = 2.5 * std::tanh ((contour - ln) / 2.5);   // große Ausreißer/Läufe der Lead begrenzen
                        target = hn + dev * leadFollow;
                    }
                    // Einschleifen von unten am Toneinsatz (pro Stimme und Einsatz etwas anders)
                    if (scoopMax > 0.0)
                    {
                        long long o = af; int back = 0;
                        while (back < 30 && semisAt (o - 1) > 0) { --o; ++back; }
                        if (back < 30)
                        {
                            const uint32_t oh = (uint32_t) ((o + frameBase) & 0xFFFFFFFF);
                            const double depth = scoopMax * (0.6 + 0.8 * hashUni (3100u + (uint32_t) sl, oh));
                            const double len = 5.0 + 5.0 * hashUni (3200u + (uint32_t) sl, oh);
                            target -= depth * std::exp (-(double) (af - o) / len);
                        }
                    }
                }
            done:
                const double hz = target > 0 ? midiToHz (target) : 0.0;
                f0S[(size_t) sl][(size_t) f] = (float) hz; pitchS[(size_t) sl][(size_t) f] = coarsePitch (hz);
                for (int c = 0; c < 192; ++c) rndS[(size_t) sl][(size_t) c * W + f] = (float) (0.66666 * hashGauss ((uint32_t) ((af + frameBase) & 0xFFFFFFFF) * 193u + (uint32_t) c, 77u + (uint32_t) sl));
                if (f == K + C / 2) status.note[(size_t) sl] = target > 0 ? (int) std::lround (target) : -1;
                if (f >= K && f < K + C)
                {   // gesungener Ton pro Bild: für die Live-Anzeige (Tastatur) und die ARA-Berechnung
                    const int nt = target > 0 ? (int) std::lround (target) : -1;
                    noteOut[(size_t) sl][(size_t) (af % (long long) frameN)] = (int16_t) nt;
                    if (onTarget) onTarget (sl, af + frameBase, nt);
                }
            }
            act[(size_t) sl] = 1;
        }
        {
            auto runOne = [&] (int sl)
            {
                auto& w = wk[(size_t) sl];
                okRun[(size_t) sl] = w.model->run (phone.data(), W, pitchS[(size_t) sl].data(), f0S[(size_t) sl].data(), rndS[(size_t) sl].data(), a48S[(size_t) sl]) ? 1 : 0;
            };
            std::vector<int> todo; for (int sl = 0; sl < kSlots; ++sl) if (act[(size_t) sl]) todo.push_back (sl);
            std::vector<std::thread> th;
            if (todo.size() > 1)
            {
                try { for (size_t i = 1; i < todo.size(); ++i) th.emplace_back (runOne, todo[i]); }
                catch (...) { }                                     // kein Thread möglich: Rest unten nacheinander
            }
            if (! todo.empty()) runOne (todo[0]);
            for (size_t i = th.size() + 1; i < todo.size(); ++i) runOne (todo[i]);
            for (auto& t : th) t.join();
        }
        for (int sl = 0; sl < kSlots; ++sl)
        {
            if (! okRun[(size_t) sl]) continue;
            auto& w = wk[(size_t) sl];
            const auto& sp = p.slot[(size_t) sl];
            (void) sp;
            if ((int) a48S[(size_t) sl].size() < W * kModelHop) a48S[(size_t) sl].resize ((size_t) W * kModelHop, 0.0f);
            {   // weiche Übergänge Ton <-> Konsonant/Pause: Konsonanten der Harmonie leiser (wie bei echten Backing-Sängern),
                // Ein-/Ausblenden über ~50 ms statt hartem An/Aus
                std::vector<double> wt ((size_t) W), ws ((size_t) W);
                for (int f = 0; f < W; ++f) wt[(size_t) f] = (f0S[(size_t) sl][(size_t) f] > 0.0f || (sp.kind == vkWhisper && lvS[(size_t) sl][(size_t) f])) ? 1.0 : 0.4;
                for (int f = 0; f < W; ++f) { double acc = 0; int c = 0; for (int k = std::max (0, f - 2); k <= std::min (W - 1, f + 2); ++k) { acc += wt[(size_t) k]; ++c; } ws[(size_t) f] = acc / c; }
                for (int k = 0; k < W * kModelHop; ++k)
                {
                    const double pos = (k + 0.5) / kModelHop - 0.5;
                    const int f0i = std::clamp ((int) std::floor (pos), 0, W - 1), f1i = std::min (W - 1, f0i + 1);
                    const double fr2 = std::clamp (pos - f0i, 0.0, 1.0);
                    a48S[(size_t) sl][(size_t) k] *= (float) (ws[(size_t) f0i] + (ws[(size_t) f1i] - ws[(size_t) f0i]) * fr2);
                }
            }

            // Pegel an die Lead anpassen (langsam)
            double orms = 0; int on = 0;
            for (int k = K * kModelHop; k < (K + C) * kModelHop; k += 2) { const double v = a48S[(size_t) sl][(size_t) k]; if (std::abs (v) > 1e-3) { orms += v * v; ++on; } }
            orms = on > 0 ? std::sqrt (orms / on) : 0.0;
            if (orms > 1e-4 && leadRms > 1e-4)
            {
                const double tg = std::clamp (leadRms / orms, 0.1, 30.0);
                w.gain = w.gain < 0 ? tg : 0.75 * w.gain + 0.25 * tg;
            }
            const double g = w.gain < 0 ? 1.0 : w.gain;

            // 48 kHz -> Plugin-Rate, Überblendung mit dem vorigen Stück
            const int bodyN = (C + X) * hop;
            body.resize ((size_t) bodyN);
            // Nahtlos anschließen: das neue Stück so verschieben, dass es phasengleich mit dem Ende des vorigen ist
            // (sonst löschen sich die beiden in der Überblendung teilweise aus -> klingt wie schlecht geschnittene Takes)
            int lag48 = 0;
            {
                const int xn48 = X * kModelHop, maxLag = kModelHop / 2;          // ±5 ms
                const int base = K * kModelHop;
                if (w.wasOn && (int) w.tail48.size() == xn48 && base - maxLag >= 0 && base + maxLag + xn48 <= (int) a48S[(size_t) sl].size())
                {
                    double et = 0; for (int k = 0; k < xn48; ++k) et += (double) w.tail48[(size_t) k] * w.tail48[(size_t) k];
                    if (et > 1e-7)
                    {
                        double best = -2.0;
                        for (int d = -maxLag; d <= maxLag; ++d)
                        {
                            double c = 0, eb = 0;
                            const float* b = a48S[(size_t) sl].data() + base + d;
                            for (int k = 0; k < xn48; k += 2) { c += (double) w.tail48[(size_t) k] * b[k]; eb += (double) b[k] * b[k]; }
                            const double sc = c / std::sqrt (et * 0.5 * eb + 1e-12) - 0.15 * std::abs (d) / maxLag;   // kleine Verschiebung bevorzugen
                            if (sc > best) { best = sc; lag48 = d; }
                        }
                    }
                }
                // Ende dieses Stücks merken (Modell-Rate, unskaliert) für den nächsten Anschluss
                const int t0 = base + lag48 + C * kModelHop;
                w.tail48.assign ((size_t) xn48, 0.0f);
                for (int k = 0; k < xn48; ++k) { const int idx = t0 + k; if (idx >= 0 && idx < (int) a48S[(size_t) sl].size()) w.tail48[(size_t) k] = a48S[(size_t) sl][(size_t) idx]; }
            }
            resample (a48S[(size_t) sl].data(), (long long) a48S[(size_t) sl].size(), (double) (K * kModelHop + lag48), (double) kModelSr / fs, bodyN, body.data());
            const int xN = X * hop;
            const double g0 = (w.gApplied < 0 || ! w.wasOn || w.tail.empty()) ? g : w.gApplied;   // Pegel am Ende des vorigen Stücks
            if (! w.tail.empty() && w.wasOn)
                for (int k = 0; k < xN; ++k) { const double a = std::sin (0.5 * kPi * (k + 0.5) / xN); const double x = a * a; body[(size_t) k] = (float) (w.tail[(size_t) k] * (1.0 - x) + body[(size_t) k] * g0 * x); }
            else
                for (int k = 0; k < xN; ++k) body[(size_t) k] *= (float) (g * k / (double) xN);
            {   // Pegelanpassung gleitend über das ganze Stück statt sprunghaft an der Naht
                for (int k = xN; k < bodyN; ++k) { const double a2 = std::min (1.0, (double) (k - xN) / std::max (1, C * hop - xN)); body[(size_t) k] *= (float) (g0 + (g - g0) * a2); }
                w.gApplied = g;
            }
            auto& out = outRing[(size_t) sl];
            for (int k = 0; k < C * hop; ++k) out[(size_t) ((s * hop + k) % (long long) ringN)] = body[(size_t) k];
            w.tail.assign (body.begin() + C * hop, body.end());
            w.wasOn = true;
            status.level[(size_t) sl] = (float) (orms * g);
        }
    }


    void chordFromNotes (const MidiFrame& mf, int& root, bool& minor)
    {
        int pcs[12] = {}; for (int i = 0; i < mf.count; ++i) pcs[mf.n[(size_t) i] % 12] = 1;
        for (int r = 0; r < 12; ++r)
        {
            if (! pcs[r]) continue;
            if (pcs[(r + 7) % 12] && pcs[(r + 4) % 12]) { root = r; minor = false; return; }
            if (pcs[(r + 7) % 12] && pcs[(r + 3) % 12]) { root = r; minor = true; return; }
        }
    }

    int chordAt (long long f) const { return f < 0 || chordRing.empty() ? -1 : chordRing[(size_t) (f % (long long) frameN)]; }

    // Akkord-Erkennung aus dem Sidechain (Algorithmus in KMChords.h, gemeinsam mit dem Chord Detector)
    void analyzeChords (long long s, std::array<double, 12>& keyChroma, bool& any)
    {
        using namespace harmony;
        any = false;
        auto get = [this] (long long k) -> double { return ringAt (scRing, k); };
        for (long long b0 = s; b0 < s + C; b0 += chords::kBlockFrames)
        {
            const long long a = (b0 + chords::kBlockFrames / 2 - chords::kWinHalf) * hop, e = (b0 + chords::kBlockFrames / 2 + chords::kWinHalf) * hop;
            const auto d = chords::analyzeWindow (get, a, e, fs);
            if (d.valid) { any = true; for (int i = 0; i < 12; ++i) keyChroma[(size_t) i] += d.chroma[(size_t) i]; }
            chDecider.step (d, b0, s, [this] (long long f, int c) { chordRing[(size_t) (f % (long long) frameN)] = (int16_t) c; });
        }
    }

    // Akkorde von außen (ARA + Chord Detector): pro Bild vorgegeben, Tonart aus den Akkordtönen
    void useExternalChords (long long s)
    {
        using namespace harmony;
        std::array<double, 12> ch {}; bool anyC = false;
        for (long long f = s; f < s + C; ++f)
        {
            const long long af = f + frameBase;
            const int c = af >= 0 && af < (long long) extChords->size() ? (*extChords)[(size_t) af] : -1;
            chordRing[(size_t) (f % (long long) frameN)] = (int16_t) c;
            if (c >= 0)
            {
                const int r = c / 2; const bool mi = (c & 1) != 0;
                ch[(size_t) r] += 1.0; ch[(size_t) ((r + (mi ? 3 : 4)) % 12)] += 0.8; ch[(size_t) ((r + 7) % 12)] += 0.8;
                anyC = true;
            }
        }
        if (! anyC) return;
        key.decay (0.93); key.add (ch); key.estimate();
        status.keyTonic = key.tonic; status.keyMinor = key.minor; status.keyKnown = true;
    }

    void updateKey (long long s)
    {
        using namespace harmony;
        std::array<double, 12> ch {}; bool hasBeat = false;
        analyzeChords (s, ch, hasBeat);
        {   // die gesungenen Töne der Lead zählen schwächer mit (hilft, falls der Beat dünn ist)
            std::array<double, 12> lc {}; double tot = 0;
            for (long long f = s; f < s + C; ++f) { const float v = fr (f0Clean, f); if (v > 0) { lc[(size_t) (((int) std::lround (hzToMidi (v)) % 12 + 12) % 12)] += 1; tot += 1; } }
            if (tot > 0) for (int i = 0; i < 12; ++i) ch[(size_t) i] += (hasBeat ? 0.35 * 6.0 : 1.0) * lc[(size_t) i] / tot;
        }
        double sum = 0; for (double v : ch) sum += v;
        if (sum <= 0) return;
        key.decay (0.93); key.add (ch); key.estimate();
        status.keyTonic = key.tonic; status.keyMinor = key.minor; status.keyKnown = true;
    }

    double fs = 48000;
    int hop = 480, la = 0, latency = 0, margin = 0;
    double lvAtt = 0, lvRel = 0, lvSm = 0, lvSmDown = 0, lvLongC = 0, lvUpC = 0, lvEnv = 0, lvGainDb = 0, lvTargetDb = 0, lvLong = -100; int lvCnt = 0;
    size_t ringN = 0, frameN = 0;
    std::array<std::vector<float>, 2> leadRing;
    std::vector<float> monoRing, scRing;
    std::array<std::vector<char>, harmony::kSlots> lvS;
    std::array<std::vector<float>, harmony::kSlots> outRing;
    std::vector<MidiFrame> midiRing;
    std::vector<float> f0Raw, f0Clean, eDb;
    std::array<std::vector<int>, harmony::kSlots> assigned;
    std::array<std::vector<int16_t>, harmony::kSlots> noteOut;
    harmony::KeyDetector manualKey;
    std::vector<int> noteRing; std::vector<uint8_t> changeRing;
    long long plannedTo = 0, cleanedTo = 0, plStart = 0, frameBase = 0;
    int plCur = -1000, plCand = -1000, plCnt = 0;
    std::vector<double> leadSm;
    std::vector<int> mainLine;
    std::atomic<long long> writePos { 0 }, chunkDone { 0 };
    long long nextChunk = -1, trackPos = 0, lastMidiChunk = -100000, lastBeatChunk = -100000;
    std::array<uint8_t, 12> held {}; int heldN = 0;
    std::atomic<bool> active { false }, restartRequested { false }, reloadRequested { false }, workerRun { false }, offline { false }, paramsDirty { false };
    Params prm;
    std::mutex paramMx, cvMx, doneMx;
    std::condition_variable cv, doneCv;
    std::thread worker;
    std::array<SlotRt, harmony::kSlots> slotRt {};
    std::array<SlotWk, harmony::kSlots> wk {};
    PitchTracker tracker;
    std::shared_ptr<ContentModel> content;   // bleibt über prepare() hinweg geladen
    harmony::KeyDetector key;
    std::array<Doubler, harmony::kSlots> wideDbl;
    std::array<VoiceComp, harmony::kSlots> vcomp;
    std::vector<int16_t> chordRing;                       // erkannter Akkord pro Bild (root*2+moll, -1 = keiner)
    chords::Decider chDecider;
    const std::vector<int16_t>* extChords = nullptr;      // Akkorde von außen (Bild-Index absolut), nur offline
    double envDelayed = 0, envPeak = 0;
    std::chrono::steady_clock::time_point retryAt {};
    int underruns = 0; unsigned blockCount = 0;
    std::vector<float> seg, wav16, feats, phone, body;
    std::array<std::vector<float>, harmony::kSlots> f0S, rndS, a48S;   // pro Stimme (Modelle rechnen gleichzeitig)
    std::array<std::vector<int64_t>, harmony::kSlots> pitchS;
};


//==============================================================================
// Komplette Aufnahme offline durchrechnen (für ARA / "im Hintergrund berechnen").
// Ergebnis: pro eingeschalteter Stimme ein Monosignal gleicher Länge und Rate (Timing-Humanize schon drin,
// Pegel und Panorama NICHT – die werden beim Abspielen live gemischt).
struct OfflineHarmonyJob
{
    std::shared_ptr<ContentModel> content;
    std::array<std::shared_ptr<VoiceModel>, harmony::kSlots> voices {};
    HarmonyEngine::Params params;                          // slot[i].on = soll berechnet werden
    std::array<float*, harmony::kSlots> out {};            // Ziel pro Stimme (Länge n), nullptr = nicht gebraucht
    std::array<long long, harmony::kSlots> writeFrom {};   // ab hier schreiben (Fortsetzen einer begonnenen Berechnung)
    std::array<std::vector<int8_t>*, harmony::kSlots> notesOut {};   // gesungener Ton pro Bild (MIDI, -1 = keiner)
    std::function<void (long long validSamples)> progress; // wie weit die Ausgabe schon gültig ist
    std::atomic<bool>* cancel = nullptr;
    std::vector<int16_t> chords;                           // BEAT über ARA: Akkord pro Bild (10 ms), leer = Sidechain

    bool run (const float* const* in, int numCh, long long n, double sr)
    {
        if (! content) return false;
        HarmonyEngine e;
        e.loadContent = [c = content] { return c; };
        e.loadVoice = [this] (int s) { return voices[(size_t) s]; };
        constexpr int B = 4096;
        e.prepare (sr, B);
        auto p = params; p.enabled = true; p.master = 1.0f; p.humanize = 0.0f;
        long long startAt = n;
        for (int s = 0; s < harmony::kSlots; ++s)
        {
            p.slot[(size_t) s].level = 1.0f; p.slot[(size_t) s].pan = 0.0f;
            if (! voices[(size_t) s] || out[(size_t) s] == nullptr) p.slot[(size_t) s].on = false;
            if (p.slot[(size_t) s].on) startAt = std::min (startAt, writeFrom[(size_t) s]);
        }
        if (startAt >= n) startAt = 0;
        // Fortsetzen: 3 s Vorlauf (die KI braucht Kontext), gleiches Rauschen über frameBase
        const long long hopN = std::max (1LL, (long long) std::lround (sr / 100.0));
        const long long st = startAt > 0 ? std::max (0LL, startAt - (long long) (3.0 * sr)) / hopN * hopN : 0;
        e.setFrameBase (st / hopN);
        if (! chords.empty()) e.setExternalChords (&chords);
        e.onTarget = [this, hopN] (int sl, long long frame, int nt)
        {
            auto* v = notesOut[(size_t) sl];
            if (v == nullptr || frame < 0 || frame >= (long long) v->size()) return;
            if (frame * hopN < writeFrom[(size_t) sl]) return;
            (*v)[(size_t) frame] = (int8_t) std::clamp (nt, -1, 127);
        };
        e.setParams (p);
        e.setNonRealtime (true);
        std::vector<float> l (B), r (B), hl (B), hr (B), scratch ((size_t) B * harmony::kSlots);
        std::array<float*, harmony::kSlots> so {};
        for (int s = 0; s < harmony::kSlots; ++s) so[(size_t) s] = scratch.data() + (size_t) s * B;
        const long long xf = (long long) (0.05 * sr);       // Überblendung beim Fortsetzen
        long long fed = 0, lat = -1;
        while (true)
        {
            if (cancel != nullptr && cancel->load()) return false;
            const int m = B;
            for (int i = 0; i < m; ++i)
            {
                const long long k = st + fed + i;
                l[(size_t) i] = k < n ? in[0][k] : 0.0f;
                r[(size_t) i] = k < n ? in[numCh > 1 ? 1 : 0][k] : 0.0f;
            }
            e.process (l.data(), r.data(), 2, m, nullptr, nullptr, hl.data(), hr.data(), so.data());
            if (lat < 0) lat = e.latencySamples();
            for (int s = 0; s < harmony::kSlots; ++s)
            {
                if (out[(size_t) s] == nullptr || ! p.slot[(size_t) s].on) continue;
                const long long wf = writeFrom[(size_t) s];
                for (int i = 0; i < m; ++i)
                {
                    const long long j = st + fed + i - lat;
                    if (j < wf || j < 0 || j >= n) continue;
                    const float v = so[(size_t) s][i];
                    if (wf > 0 && j < wf + xf) { const float w = (float) (j - wf) / (float) xf; out[(size_t) s][j] = out[(size_t) s][j] * (1.0f - w) + v * w; }
                    else out[(size_t) s][j] = v;
                }
            }
            fed += m;
            const long long valid = std::min (n, std::max (startAt, st + fed - lat));
            if (progress) progress (valid);
            if (valid >= n) break;
        }
        return true;
    }
};

} // namespace km
