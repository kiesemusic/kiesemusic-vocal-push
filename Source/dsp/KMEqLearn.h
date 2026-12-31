#pragma once
// KieseMusic Vocal Mix Designer – MANUAL EQ: Zuhören (Nachrichten-Thread, nicht Echtzeit)
//   VoiceListener: hört die Stimme ab (Analyzer-Ring, ~48 kHz), nur gesungene Stellen, jeder gesungene Ton zählt gleich
//   findResonances: feste Resonanzen (für RESONANZEN FEST / DYNAMISCH)
//   suggestEq:      EQ-Vorschlag für LEARN (Vergleich mit einer typischen Gesangs-Klangkurve)
#include "KMEqLook.h"
#include "KMManualEq.h"
#include "KMScope.h"
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>

namespace km
{
namespace eq
{
class VoiceListener
{
public:
    static constexpr int NL = 8192, HOP = 2048;
    void start (double sampleRate, uint32_t ringPos)
    {
        sr = sampleRate; last = ringPos; since = 0;
        fft.prepare (NL);
        win.assign (NL, 0.0); for (int i = 0; i < NL; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * kPi * i / (NL - 1));
        buf.assign (NL, {}); tmp.assign (NL, 0.0f); dec.assign (2048, 0.0f); scratch.assign (600, 0.0);
        acc.assign (128 * (NL / 2), 0.0); cnt.assign (128, 0);
        voicedSec = 0; f0s.clear();
        running = true;
    }
    void stop() { running = false; }
    bool isRunning() const { return running; }
    double seconds() const { return voicedSec; }

    // neue Werte aus dem Ring holen und auswerten
    void feed (const SampleRing& ring)
    {
        if (! running) return;
        const uint32_t w = ring.writeIndex();
        uint32_t avail = w - last;
        if (avail > SampleRing::kSize - NL) { last = w - (SampleRing::kSize - NL); avail = w - last; }
        since += (int) avail; last = w;
        while (since >= HOP)
        {
            since -= HOP;
            const uint32_t end = w - (uint32_t) since;
            for (int i = 0; i < NL; ++i) tmp[(size_t) i] = ring.at (end - (uint32_t) NL + (uint32_t) i);
            frame();
        }
    }

    // Mittleres Spektrum (dB je Bin, Pegel normiert), jeder Ton gleich gewichtet; leer, wenn zu wenig gehört
    std::vector<double> ltas() const
    {
        std::vector<double> L ((size_t) NL / 2, -200.0);
        std::vector<double> sum ((size_t) NL / 2, 0.0); int n = 0;
        for (int nn = 0; nn < 128; ++nn) if (cnt[(size_t) nn] >= 2) { for (int i = 0; i < NL / 2; ++i) sum[(size_t) i] += acc[(size_t) (nn * (NL / 2) + i)] / cnt[(size_t) nn]; ++n; }
        if (n == 0) return {};
        for (int i = 0; i < NL / 2; ++i) L[(size_t) i] = 10.0 * std::log10 (sum[(size_t) i] / n + 1e-20);
        return L;
    }
    double binHz() const { return sr / NL; }
    // gesungene Töne mit genug Material, und ihr Spektrum (dB je Bin)
    std::vector<int> notes() const { std::vector<int> v; for (int nn = 0; nn < 128; ++nn) if (cnt[(size_t) nn] >= 2) v.push_back (nn); return v; }
    double noteDb (int note, int bin) const { return 10.0 * std::log10 (acc[(size_t) (note * (NL / 2) + bin)] / std::max (1, cnt[(size_t) note]) + 1e-20); }
    double f0Percentile (double p) const
    {
        if (f0s.empty()) return 0.0;
        auto v = f0s; const size_t k = (size_t) std::clamp (p * (double) (v.size() - 1), 0.0, (double) v.size() - 1);
        std::nth_element (v.begin(), v.begin() + (long) k, v.end()); return v[k];
    }

private:
    void frame()
    {
        double e = 0; for (int i = NL - 4096; i < NL; ++i) e += (double) tmp[(size_t) i] * tmp[(size_t) i];
        if (10.0 * std::log10 (e / 4096 + 1e-20) < -50.0) return;
        // Tonhöhe: Mitte des Fensters auf ~12 kHz (Mittel über D Werte als einfacher Tiefpass)
        const int D = std::max (1, (int) std::lround (sr / 12000.0)); const double ys = sr / D;
        const int W = (int) (0.04 * ys), tmax = std::min ((int) (ys / 70.0), 500), tmin = std::max (2, (int) (ys / 1100.0));
        const int need = W + tmax; const int startS = NL / 2 - need * D / 2;
        if (startS < 0 || need > (int) dec.size()) return;
        for (int i = 0; i < need; ++i) { double s = 0; for (int j = 0; j < D; ++j) s += tmp[(size_t) (startS + i * D + j)]; dec[(size_t) i] = (float) (s / D); }
        double conf = 0; const double f0 = yinDetect (dec.data(), W, tmin, tmax, ys, scratch.data(), conf);
        if (f0 < 60.0 || conf < 0.8) return;
        for (int i = 0; i < NL; ++i) buf[(size_t) i] = tmp[(size_t) i] * win[(size_t) i];
        fft.run (buf.data(), false);
        double t = 0; for (int i = 0; i < NL / 2; ++i) t += std::norm (buf[(size_t) i]);
        if (t <= 0) return;
        const int note = std::clamp ((int) std::lround (69 + 12 * std::log2 (f0 / 440.0)), 0, 127);
        for (int i = 0; i < NL / 2; ++i) acc[(size_t) (note * (NL / 2) + i)] += std::norm (buf[(size_t) i]) / t;
        ++cnt[(size_t) note];
        voicedSec += HOP / sr; f0s.push_back (f0);
    }
    double sr = 48000, voicedSec = 0; uint32_t last = 0; int since = 0; bool running = false;
    Fft fft; std::vector<double> win, scratch, acc; std::vector<std::complex<double>> buf; std::vector<float> tmp, dec; std::vector<int> cnt; std::vector<double> f0s;
};

// ------------------------------------------------------------------ feste Resonanzen finden
struct Resonance { double freq = 1000, excessDb = 0, q = 10; };
inline std::vector<Resonance> findResonances (const VoiceListener& vl, int maxN = 6, double minShare = 0.6)
{
    const auto L = vl.ltas(); const double binHz = vl.binHz();
    std::vector<Resonance> out; if (L.empty()) return out;
    const auto nts = vl.notes();
    if (nts.size() < 3) return out;                     // zu wenig verschiedene Töne: Obertöne und Resonanzen nicht zu trennen
    const int K = (int) L.size();
    std::vector<double> E ((size_t) K, -200.0), v;
    for (int i = 1; i < K; ++i)
    {
        const double fc = i * binHz; const int a = std::max (1, (int) (fc * 0.891 / binHz)), b = std::min (K - 1, (int) (fc * 1.122 / binHz) + 1);
        v.assign (L.begin() + a, L.begin() + b + 1); std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end()); E[(size_t) i] = v[v.size() / 2];
    }
    std::vector<Resonance> pk;
    for (int i = 2; i < K - 2; ++i)
    {
        const double fc = i * binHz; if (fc < 150.0 || fc > 6500.0) continue;      // Zischlaute macht der De-Esser
        const double e = L[(size_t) i] - E[(size_t) i];
        if (e > 3.0 && L[(size_t) i] >= L[(size_t) i - 1] && L[(size_t) i] >= L[(size_t) i + 1] && L[(size_t) i] > L[(size_t) i - 2] && L[(size_t) i] > L[(size_t) i + 2])
        {
            int a = i, b = i; while (a > 1 && L[(size_t) a] > L[(size_t) i] - 3) --a; while (b < K - 1 && L[(size_t) b] > L[(size_t) i] - 3) ++b;
            const double bw = std::max (2.0 * binHz, (b - a) * binHz), q = fc / bw;
            // echte Resonanz: steht bei (fast) allen gesungenen Tönen an dieser Stelle heraus, nicht nur bei einem (dann wäre es ein Oberton)
            int hit = 0;
            for (int nn : nts)
            {
                const double c0 = vl.noteDb (nn, i);
                double side = 0; int sc = 0; for (int d = 4; d <= 12; d += 2) { side += vl.noteDb (nn, std::max (1, i - d)) + vl.noteDb (nn, std::min (K - 1, i + d)); sc += 2; }
                if (c0 - side / sc > 2.0) ++hit;
            }
            if (q >= 3.0 && hit >= (int) std::ceil (minShare * (double) nts.size())) pk.push_back ({ fc, e, std::clamp (q, 3.0, 30.0) });
        }
    }
    std::sort (pk.begin(), pk.end(), [] (const Resonance& a, const Resonance& b) { return a.excessDb > b.excessDb; });
    for (auto& p : pk) { bool near = false; for (auto& s : out) near = near || std::abs (std::log2 (p.freq / s.freq)) < 1.0 / 6.0; if (! near) out.push_back (p); if ((int) out.size() >= maxN) break; }
    std::sort (out.begin(), out.end(), [] (const Resonance& a, const Resonance& b) { return a.freq < b.freq; });
    return out;
}

// ------------------------------------------------------------------ EQ-Vorschlag
// Typische Klangkurve einer fertig gemischten Gesangsspur (Pegel relativ, dB), über der Frequenz.
inline double vocalTarget (double f)
{
    static const double fq[] = { 150, 200, 300, 500, 800, 1000, 1500, 2000, 3000, 4000, 5000, 6300, 8000, 10000, 12500, 16000 };
    static const double db[] = { -6, -2, 0, 0, -2, -3, -5, -6, -6.5, -7.5, -9.5, -11.5, -13.5, -16, -19, -25 };
    const int n = 16;
    if (f <= fq[0]) return db[0];
    if (f >= fq[n - 1]) return db[n - 1];
    for (int i = 0; i + 1 < n; ++i) if (f < fq[i + 1]) { const double t = std::log (f / fq[i]) / std::log (fq[i + 1] / fq[i]); return db[i] + t * (db[i + 1] - db[i]); }
    return 0.0;
}
// liefert bis zu 6 Bänder: Low Cut, bis zu 4 Glocken, ein hoher Kuhschwanz
inline std::vector<BandParams> suggestEq (const std::vector<double>& L, double binHz, double f0low, double f0med)
{
    std::vector<BandParams> out; if (L.empty()) return out;
    const int K = (int) L.size();
    // geglättet auf 1/3 Oktave, Stützstellen alle 1/12 Oktave von 60 Hz bis 16 kHz
    std::vector<double> fs, S, D;
    for (double f = 60.0; f <= 16000.0; f *= std::pow (2.0, 1.0 / 12.0))
    {
        const int a = std::max (1, (int) (f / 1.122 / binHz)), b = std::min (K - 1, (int) (f * 1.122 / binHz) + 1);
        double p = 0; for (int i = a; i <= b; ++i) p += std::pow (10.0, L[(size_t) i] / 10.0);
        fs.push_back (f); S.push_back (10.0 * std::log10 (p / (b - a + 1) + 1e-20));
    }
    const int n = (int) fs.size();
    const double lowEdge = std::max (180.0, 1.6 * std::max (80.0, f0med));          // darunter: Grundtöne, nicht anfassen
    double m = 0; int c = 0; for (int i = 0; i < n; ++i) if (fs[(size_t) i] >= 300 && fs[(size_t) i] <= 3000) { m += S[(size_t) i] - vocalTarget (fs[(size_t) i]); ++c; }
    m /= std::max (1, c);
    D.resize ((size_t) n); for (int i = 0; i < n; ++i) D[(size_t) i] = S[(size_t) i] - vocalTarget (fs[(size_t) i]) - m;
    // 1) Low Cut unter dem tiefsten Grundton
    {
        BandParams b; b.on = true; b.type = LowCut; b.freq = std::clamp (0.62 * (f0low > 0 ? f0low : 120.0), 50.0, 170.0); b.q = 0.71; b.slope = 2; out.push_back (b);
    }
    // 2) Glocken, gierig: größte Abweichung zuerst, dann deren Wirkung abziehen
    std::vector<bool> used ((size_t) n, false); double boost = 0;
    for (int it = 0; it < 4; ++it)
    {
        int best = -1; double bv = 0;
        for (int i = 0; i < n; ++i) if (! used[(size_t) i] && (boost < 6.0 || D[(size_t) i] > 0.0) && fs[(size_t) i] >= lowEdge && fs[(size_t) i] <= 8000.0 && std::abs (D[(size_t) i]) > std::abs (bv)) { bv = D[(size_t) i]; best = i; }
        if (best < 0 || std::abs (bv) < 1.5) break;
        int a = best, b = best; while (a > 0 && std::abs (D[(size_t) a]) > 0.5 * std::abs (bv) && (D[(size_t) a] > 0) == (bv > 0)) --a;
        while (b < n - 1 && std::abs (D[(size_t) b]) > 0.5 * std::abs (bv) && (D[(size_t) b] > 0) == (bv > 0)) ++b;
        const double bwOct = std::clamp ((b - a) / 12.0, 0.33, 3.0);
        const double g = std::clamp (-0.65 * bv, bwOct > 1.5 ? -4.0 : -6.0, 3.5);
        const double r = std::pow (2.0, bwOct), q = std::clamp (std::sqrt (r) / (r - 1.0), 0.4, 5.0);
        BandParams bp; bp.on = true; bp.type = Bell; bp.freq = fs[(size_t) best]; bp.gainDb = std::round (g * 10.0) / 10.0; bp.q = q; out.push_back (bp);
        for (int i = 0; i < n; ++i)
        {
            const double d = std::log2 (fs[(size_t) i] / bp.freq) / (0.5 * bwOct); D[(size_t) i] += g * std::exp (-0.5 * d * d) / 0.65;
            if (std::abs (std::log2 (fs[(size_t) i] / bp.freq)) < std::max (0.25, 0.5 * bwOct)) used[(size_t) i] = true;     // dort kein zweites Band
        }
        boost += std::max (0.0, g);                      // insgesamt höchstens ~6 dB anheben, absenken geht weiter
    }
    // 3) Luft: Bereich 9–14 kHz
    {
        double a = 0; int k = 0; for (int i = 0; i < n; ++i) if (fs[(size_t) i] >= 9000 && fs[(size_t) i] <= 14000) { a += D[(size_t) i]; ++k; }
        a /= std::max (1, k);
        if (std::abs (a) > 2.0) { BandParams b; b.on = true; b.type = HighShelf; b.freq = 9500.0; b.q = 0.71; b.gainDb = std::round (std::clamp (-0.6 * a, -4.0, std::max (0.0, std::min (4.0, 8.0 - boost))) * 10.0) / 10.0; if (std::abs (b.gainDb) >= 1.0) out.push_back (b); }
    }
    return out;
}

} // namespace eq
} // namespace km
