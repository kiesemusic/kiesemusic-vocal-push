// KieseMusic Vocal Mix Designer – BODY-Engine (v2, „smart“)
// Ziel: dünnen Stimmen (gerade hohen Frauenstimmen) Fülle, Tiefe und Fundament geben, ohne Rumpeln und ohne Mulm.
//
// Wie es funktioniert:
//  1. Die Engine hört mit, wo der Grundton der Stimme gerade liegt (leichte YIN-Analyse, ~25x pro Sekunde, auf 12 kHz
//     heruntergerechnet) und bildet daraus einen ruhigen Bezugston (Median der letzten ~2,5 s, weich gleitend).
//  2. Sie misst laufend, wie „dünn“ die Stimme ist: Pegel im Grundton-Bereich im Verhältnis zur Präsenz (2–4 kHz).
//     Je dünner, desto mehr Fülle; eine schon volle Stimme bekommt nur wenig dazu.
//  3. Klang (alles mit Zustandsvariablen-Filtern, die beim Gleiten nicht knacksen):
//     - Fundament: breite Anhebung genau auf dem Grundton-Bereich der Stimme (folgt Frau/Mann automatisch)
//     - Brust/Wärme: sanftes Kuhschwanz-Regal knapp über dem Grundton
//     - Rumpelschutz: steiles Hochpass knapp unter dem tiefsten gesungenen Ton – angehoben wird nur, was zur Stimme gehört
//     - Mulm-Wächter: dynamische Absenkung im Bereich 2–3x Grundton, nur wenn sich dort etwas staut (kein „dumpf“)
//     - Plopp-/Pausenschutz: bei Plopps und in Pausen/Atmern geht die Anhebung zurück (kein Pumpen von Wind und Rauschen)
//     - BODY+ (über 100 %): zusätzlich weiche Obertöne aus dem Grundton-Band (Dichte), damit die Fülle auch auf
//       kleinen Lautsprechern ankommt
//  Negative Werte (Richtung „dünner“) verhalten sich wie bisher.
#pragma once
#include "KMDsp.h"
#include <vector>
#include <array>
#include <algorithm>
#include <cmath>

namespace km
{

// Zustandsvariablen-Filter (TPT, Andrew Simper) – weich modulierbar
struct Svf
{
    double g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, A = 1;
    std::array<double, 2> ic1 {}, ic2 {};
    enum Mode { LP, HP, BP, Bell, LowShelf } mode = Bell;
    void set (Mode m, double fs, double f, double q, double gainDb = 0.0)
    {
        mode = m;
        f = std::clamp (f, 10.0, 0.45 * fs);
        A = std::pow (10.0, gainDb / 40.0);
        g = std::tan (kPi * f / fs);
        k = 1.0 / q;
        if (m == Bell) k = 1.0 / (q * A);
        if (m == LowShelf) g /= std::sqrt (A);
        a1 = 1.0 / (1.0 + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void reset() { ic1 = {}; ic2 = {}; }
    inline double process (double v0, int ch)
    {
        double& s1 = ic1[(size_t) ch]; double& s2 = ic2[(size_t) ch];
        const double v3 = v0 - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1; s2 = 2.0 * v2 - s2;
        switch (mode)
        {
            case LP: return v2;
            case HP: return v0 - k * v1 - v2;
            case BP: return v1;
            case Bell: return v0 + k * (A * A - 1.0) * v1;
            case LowShelf: return v0 + k * (A - 1.0) * v1 + (A * A - 1.0) * v2;
        }
        return v0;
    }
};

class BodyEngine
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        D = std::max (1, (int) std::lround (fs / 12000.0)); dfs = fs / D;
        aa.lowPass (fs, std::min (3000.0, 0.2 * fs));
        W = 512; tauMax = (int) (dfs / 70.0); tauMin = (int) (dfs / 900.0);
        ring.assign ((size_t) W, 0.0f); frame.assign ((size_t) W, 0.0f); dbuf.assign ((size_t) tauMax + 4, 0.0);
        hop = (int) (dfs / 25.0);
        updEvery = std::max (16, (int) (fs / 1500.0));
        envC  = std::exp (-1.0 / (0.30 * fs));
        fastC = std::exp (-1.0 / (0.004 * fs));
        slowC = std::exp (-1.0 / (0.25 * fs));
        gateA = std::exp (-1.0 / (0.03 * fs)); gateR = std::exp (-1.0 / (0.20 * fs));
        glideC = std::exp (-1.0 / (0.8 * fs / updEvery));
        smoothC = std::exp (-1.0 / (0.05 * fs / updEvery));
        reset();
    }
    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f); w = dc = hc = uc = 0;
        hist.fill (0.0); hn = hp = 0; fRef = fGlide = 200.0; voicedNow = false;
        eLow = eMid = ePres = eMud = 1.0e-9; subFast = subSlow = 1.0e-9; gate = 0;
        curF0Db = curShelfDb = curMudDb = curDens = 0; curHp = 0;
        for (auto* s : { &hpA, &hpB, &f0Bell, &chest, &mud, &densBp, &densHp, &aLow, &aMid, &aPres, &aMud, &aSub }) s->reset();
        aa.reset();
        configureAnalysis();
        updateFilters (true);
    }

    // amount: -1 .. +2  (über 1 = BODY+)
    void setAmount (double a) { amount = std::clamp (a, -1.0, 2.0); }

    // Diagnose / Grafik
    double referenceHz() const { return fGlide; }
    double thinness() const { return thin; }
    double fundamentalDb() const { return curF0Db; }
    double mudCutDb() const { return curMudDb; }

    // Analyse auf der Mono-Summe, einmal pro Sample
    inline void analyse (double mono)
    {
        // Tonhöhe (dezimiert)
        const double y = aa.process (mono, 0);
        if (++dc >= D)
        {
            dc = 0; ring[(size_t) w] = (float) y; w = (w + 1) % W;
            if (++hc >= hop) { hc = 0; pitchStep(); }
        }
        // Bänder (Pegel)
        const double l = aLow.process (mono, 0), m = aMud.process (mono, 0), p = aPres.process (mono, 0), md = aMid.process (mono, 0);
        eLow  = envC * eLow  + (1 - envC) * l * l;
        eMud  = envC * eMud  + (1 - envC) * m * m;
        ePres = envC * ePres + (1 - envC) * p * p;
        eMid  = envC * eMid  + (1 - envC) * md * md;
        const double s = aSub.process (mono, 0);
        subFast = fastC * subFast + (1 - fastC) * s * s;
        subSlow = slowC * subSlow + (1 - slowC) * s * s;
        // Stimme da? (stimmhaft und nicht nur Rauschen)
        const double tgt = voicedNow ? 1.0 : 0.0;
        gate = tgt > gate ? gateA * gate + (1 - gateA) * tgt : gateR * gate + (1 - gateR) * tgt;
        if (++uc >= updEvery) { uc = 0; updateFilters (false); }
    }

    inline double process (double x, int ch)
    {
        if (amount <= 0.0005) return x;
        double v = hpA.process (x, ch);
        v = hpB.process (v, ch);
        v = f0Bell.process (v, ch);
        v = chest.process (v, ch);
        v = mud.process (v, ch);
        if (curDens > 1.0e-4)
        {
            // Dichte: Grundton-Band weich anzerren, nur die neu entstandenen Obertöne dazumischen
            const double b = densBp.process (v, ch);
            const double env = std::sqrt (eLow) * 1.4 + 1.0e-5;          // pegelunabhängig anzerren
            const double u = std::tanh (b / env);
            const double nl = env * (0.7 * u * u + 0.3 * (u - 0.76 * b / env));   // gerade (Oktave, warm) + etwas ungerade
            v += curDens * densHp.process (nl, ch);
        }
        return v;
    }

private:
    void configureAnalysis()
    {
        aLow.set (Svf::BP, fs, fGlide, 1.4);
        aMud.set (Svf::BP, fs, std::clamp (fGlide * 2.2, 350.0, 650.0), 1.6);
        aMid.set (Svf::BP, fs, 1000.0, 0.9);
        aPres.set (Svf::BP, fs, 3000.0, 0.8);
        aSub.set (Svf::LP, fs, std::clamp (fGlide * 0.6, 45.0, 150.0), 0.7);
    }

    void updateFilters (bool snap)
    {
        // Bezugston weich gleiten lassen
        fGlide = snap ? fRef : glideC * fGlide + (1 - glideC) * fRef;
        configureAnalysis();
        const double a = std::max (0.0, amount);

        // Wie dünn ist die Stimme? Grundton-Band gegen Präsenz (in dB). Volle Stimme ~ +6 dB, dünne ~ -8 dB.
        const double rel = 10.0 * std::log10 ((eLow + 1e-12) / (ePres + 1e-12));
        thin = std::clamp ((6.0 - rel) / 14.0, 0.0, 1.0);

        // Plopp-Schutz: plötzlicher Tiefbass-Stoß -> Anhebung kurz zurücknehmen
        const double spike = subFast / (subSlow + 1e-12);
        const double plosive = std::clamp ((spike - 3.0) / 6.0, 0.0, 1.0);
        const double act = (0.25 + 0.75 * gate) * (1.0 - 0.8 * plosive);

        const double base = std::min (a, 1.0), plus = std::max (0.0, a - 1.0);
        const double f0Db    = act * (base * (5.0 + 4.0 * thin) + plus * (3.0 + 3.0 * thin));
        const double shelfDb = act * (base * (2.0 + 2.5 * thin) + plus * 2.5);
        // Mulm-Wächter: staut sich 2–3x Grundton im Verhältnis zur Mitte, wird dort abgesenkt
        const double mudRel = 10.0 * std::log10 ((eMud + 1e-12) / (eMid + 1e-12));
        const double mudDb  = -std::clamp ((mudRel - 4.0) * 0.6, 0.0, 6.0) * std::min (1.0, a) - 1.0 * a * gate;
        const double dens   = plus * 0.9 * act;

        const double c = snap ? 0.0 : smoothC;
        curF0Db    = c * curF0Db    + (1 - c) * f0Db;
        curShelfDb = c * curShelfDb + (1 - c) * shelfDb;
        curMudDb   = c * curMudDb   + (1 - c) * mudDb;
        curDens    = c * curDens    + (1 - c) * dens;

        const double hpHz = std::clamp (fGlide * 0.5, 45.0, 150.0) * std::min (1.0, a * 4.0 + 0.0001);
        hpA.set (Svf::HP, fs, std::max (20.0, hpHz), 0.54);
        hpB.set (Svf::HP, fs, std::max (20.0, hpHz), 1.31);              // zusammen 4. Ordnung (Butterworth)
        f0Bell.set (Svf::Bell, fs, fGlide * 1.05, 0.75, curF0Db);
        chest.set (Svf::LowShelf, fs, std::clamp (fGlide * 1.25, 150.0, 420.0), 0.6, curShelfDb);
        mud.set (Svf::Bell, fs, std::clamp (fGlide * 2.2, 350.0, 650.0), 1.3, curMudDb);
        densBp.set (Svf::BP, fs, fGlide * 1.2, 0.9);
        densHp.set (Svf::HP, fs, fGlide * 1.6, 0.7);
    }

    void pitchStep()
    {
        voicedNow = false;
        double e = 0;
        for (int i = 0; i < W; ++i) { frame[(size_t) i] = ring[(size_t) ((w + i) % W)]; e += (double) frame[(size_t) i] * frame[(size_t) i]; }
        if (std::sqrt (e / W) < 0.004) return;
        const int len = W - tauMax - 1;
        double run = 0; dbuf[0] = 1.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double s = 0; const float* p = frame.data(); const float* q = frame.data() + tau;
            for (int j = 0; j < len; ++j) { const double df = (double) p[j] - q[j]; s += df * df; }
            run += s; dbuf[(size_t) tau] = run > 0 ? s * tau / run : 1.0;
        }
        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (dbuf[(size_t) tau] < 0.18) { while (tau + 1 < tauMax && dbuf[(size_t) tau + 1] < dbuf[(size_t) tau]) ++tau; best = tau; break; }
        if (best < 0) return;
        const double f = dfs / best;
        if (f < 70.0 || f > 900.0) return;
        voicedNow = true;
        hist[(size_t) hp] = f; hp = (hp + 1) % (int) hist.size(); hn = std::min (hn + 1, (int) hist.size());
        // ruhiger Bezugston: unteres Drittel der letzten Töne (der Grundton-Bereich, nicht die Spitzentöne)
        std::array<double, 64> t {}; std::copy (hist.begin(), hist.begin() + hn, t.begin());
        std::sort (t.begin(), t.begin() + hn);
        fRef = t[(size_t) (hn / 3)];
    }

    double fs = 48000, dfs = 12000, amount = 0, thin = 0;
    int D = 4, W = 512, tauMax = 171, tauMin = 13, hop = 480, w = 0, dc = 0, hc = 0, uc = 0, updEvery = 32;
    Biquad aa;
    std::vector<float> ring, frame; std::vector<double> dbuf;
    std::array<double, 64> hist {}; int hn = 0, hp = 0;
    double fRef = 200, fGlide = 200; bool voicedNow = false;
    double eLow = 0, eMid = 0, ePres = 0, eMud = 0, subFast = 0, subSlow = 0, gate = 0;
    double envC = 0, fastC = 0, slowC = 0, gateA = 0, gateR = 0, glideC = 0, smoothC = 0;
    double curF0Db = 0, curShelfDb = 0, curMudDb = 0, curDens = 0, curHp = 0;
    Svf hpA, hpB, f0Bell, chest, mud, densBp, densHp, aLow, aMid, aPres, aMud, aSub;
};

} // namespace km
