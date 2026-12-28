// KieseMusic Chord Detector – Erkennung für komplette Songs (mit Gesang, Drums, Bass)
// Ganze Aufnahme auf einmal (ARA). Ablauf:
//   1. auf ~12 kHz herunterrechnen, STFT 4096 (≈ 340 ms), 10-ms-Raster
//   2. Drums herausrechnen: Harmonic/Percussive-Trennung per Medianfilter (nur für die Analyse)
//   3. Stimmung schätzen (A = 440 Hz ± Cent), Spektrum auf Drittel-Halbtöne, lokal normiert
//   4. Echte Töne statt Obertönen: NNLS gegen Ton-Vorlagen mit Obertonreihe -> Tonaktivität pro Note
//   5. Tonklassen getrennt für Begleitung (Diskant) und Bass
//   6. Schläge finden (Onset-Kurve + Tempo + dynamische Programmierung) oder Raster von außen
//   7. pro Schlag: Akkord-Bewertung (Dur/Moll + N), Tonart als sanfte Vorliebe, Viterbi über den ganzen Song
//   8. pro Akkord-Abschnitt: genauere Akkordart (5, sus2, sus4, dim, aug, 7, maj7, m7) nur bei klarer Evidenz
// Ergebnis pro 10-ms-Bild: Akkord-Code root*2+moll (wie bisher) und zusätzlich die Akkordart.
#pragma once
#include "KMChords.h"
#include <vector>
#include <array>
#include <complex>
#include <cmath>
#include <algorithm>
#include <numeric>
#include <atomic>
#include <cstdint>

namespace km::chords::full
{
    enum Quality : uint8_t { qMaj = 0, qMin, q5, qSus2, qSus4, qDim, qAug, q7, qMaj7, qMin7, qCount };
    inline const char* qualitySuffix (int q)
    {
        static const char* s[qCount] = { "", "m", "5", "sus2", "sus4", "dim", "aug", "7", "maj7", "m7" };
        return q >= 0 && q < qCount ? s[q] : "";
    }
    // Intervalle ab Grundton (Halbtöne) und Gewichte für die Vorlage
    struct QualDef { int n; int iv[4]; double w[4]; bool minor; double penalty; };
    inline const QualDef& qdef (int q)
    {
        static const QualDef d[qCount] = {
            { 3, { 0, 4, 7, 0 },  { 1.0, 1.0, 0.8, 0 },   false, 0.00 },   // maj
            { 3, { 0, 3, 7, 0 },  { 1.0, 1.0, 0.8, 0 },   true,  0.00 },   // min
            { 2, { 0, 7, 0, 0 },  { 1.0, 0.9, 0, 0 },     false, 0.02 },   // 5
            { 3, { 0, 2, 7, 0 },  { 1.0, 0.9, 0.8, 0 },   false, 0.06 },   // sus2
            { 3, { 0, 5, 7, 0 },  { 1.0, 0.9, 0.8, 0 },   false, 0.06 },   // sus4
            { 3, { 0, 3, 6, 0 },  { 1.0, 1.0, 0.9, 0 },   true,  0.07 },   // dim
            { 3, { 0, 4, 8, 0 },  { 1.0, 1.0, 0.9, 0 },   false, 0.09 },   // aug
            { 4, { 0, 4, 7, 10 }, { 1.0, 1.0, 0.7, 0.8 }, false, 0.04 },   // 7
            { 4, { 0, 4, 7, 11 }, { 1.0, 1.0, 0.7, 0.8 }, false, 0.05 },   // maj7
            { 4, { 0, 3, 7, 10 }, { 1.0, 1.0, 0.7, 0.8 }, true,  0.04 } }; // m7
        return d[std::clamp (q, 0, qCount - 1)];
    }

    struct Result
    {
        std::vector<int16_t> chord;      // pro Bild: root*2+moll, -1 = keiner (wie detectOffline)
        std::vector<uint8_t> quality;    // pro Bild: Quality (nur gültig wenn chord >= 0)
        std::vector<double> beats;       // gefundene Schläge (Bilder)
        double tuningCents = 0, bpm = 0, percussive = 0, melodic = 0;
        bool gridUsed = false;           // Tempo-Raster von außen passte zur Musik und wurde benutzt
        int keyTonic = 0; bool keyMinor = false;
    };

    namespace detail
    {
        inline void fft (std::vector<std::complex<float>>& a)
        {
            const size_t n = a.size();
            for (size_t i = 1, j = 0; i < n; ++i)
            {
                size_t bit = n >> 1;
                for (; j & bit; bit >>= 1) j ^= bit;
                j ^= bit;
                if (i < j) std::swap (a[i], a[j]);
            }
            for (size_t len = 2; len <= n; len <<= 1)
            {
                const double ang = -2.0 * kPiC / (double) len;
                const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
                for (size_t i = 0; i < n; i += len)
                {
                    std::complex<float> w (1.0f, 0.0f);
                    for (size_t k = 0; k < len / 2; ++k)
                    {
                        const auto u = a[i + k], v = a[i + k + len / 2] * w;
                        a[i + k] = u + v; a[i + k + len / 2] = u - v;
                        w *= wl;
                    }
                }
            }
        }
        inline float medianOf (float* v, int n) { std::nth_element (v, v + n / 2, v + n); return v[n / 2]; }
    }

    struct Options
    {
        const std::vector<double>* gridBeats = nullptr;   // Schläge von außen (Bilder, 10 ms), z. B. Tempo-Raster der DAW
        const std::atomic<bool>* cancel = nullptr;
        float* progress = nullptr;
    };

    inline Result analyze (const float* mono, long long n, double fs, const Options& opt = {})
    {
        using namespace detail;
        Result res;
        const long long frames = (long long) std::floor ((double) n / (fs / 100.0)) + 1;
        res.chord.assign ((size_t) frames, (int16_t) -1);
        res.quality.assign ((size_t) frames, (uint8_t) 0);
        auto prog = [&] (double p) { if (opt.progress != nullptr) *opt.progress = (float) p; };
        auto cancelled = [&] { return opt.cancel != nullptr && opt.cancel->load(); };
        if (n < (long long) fs) return res;

        // ---- 1. herunterrechnen auf ~12 kHz (Tiefpass + Dezimierung)
        const int D = std::max (1, (int) std::lround (fs / 12000.0));
        const double fsA = fs / D;
        std::vector<float> x ((size_t) (n / D + 1), 0.0f);
        {
            const int taps = 8 * D + 1, h = taps / 2;
            std::vector<double> k ((size_t) taps);
            double ks = 0;
            for (int i = 0; i < taps; ++i)
            {
                const double t = i - h, fc = 0.42 / D;
                const double s = t == 0 ? 2 * fc : std::sin (2 * kPiC * fc * t) / (kPiC * t);
                k[(size_t) i] = s * (0.42 - 0.5 * std::cos (2 * kPiC * i / (taps - 1)) + 0.08 * std::cos (4 * kPiC * i / (taps - 1)));
                ks += k[(size_t) i];
            }
            for (auto& v : k) v /= ks;
            for (long long o = 0; o < (long long) x.size(); ++o)
            {
                const long long c = o * D; double acc = 0;
                for (int i = 0; i < taps; ++i) { const long long j = c + i - h; if (j >= 0 && j < n) acc += k[(size_t) i] * mono[j]; }
                x[(size_t) o] = (float) acc;
            }
        }
        const long long nA = (long long) x.size();
        const double hopA = fsA / 100.0;

        // ---- 2. STFT
        constexpr int N = 4096;
        const int nb = std::min (N / 2, (int) std::ceil (4400.0 / (fsA / N)));   // bis ~4,4 kHz
        std::vector<float> mag ((size_t) frames * nb, 0.0f);
        {
            std::vector<float> win (N);
            for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPiC * i / N));
            std::vector<std::complex<float>> buf (N);
            for (long long f = 0; f < frames; ++f)
            {
                if ((f & 255) == 0) { if (cancelled()) return res; prog (0.25 * (double) f / frames); }
                const long long c = (long long) std::llround (f * hopA) - N / 2;
                for (int i = 0; i < N; ++i) { const long long j = c + i; buf[(size_t) i] = { j >= 0 && j < nA ? x[(size_t) j] * win[(size_t) i] : 0.0f, 0.0f }; }
                fft (buf);
                float* m = &mag[(size_t) f * nb];
                for (int b = 0; b < nb; ++b) m[b] = std::abs (buf[(size_t) b]);
            }
        }
        const double binHz = fsA / N;

        // Onset-Kurve für die Schlag-Suche: eigene kurze STFT (512 ≈ 43 ms), damit Einsätze zeitgenau liegen
        std::vector<double> onset ((size_t) frames, 0.0);
        {
            constexpr int No = 512;
            std::vector<float> win (No), prev (No / 2, 0.0f), cur (No / 2);
            for (int i = 0; i < No; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPiC * i / No));
            std::vector<std::complex<float>> buf (No);
            for (long long f = 0; f < frames; ++f)
            {
                const long long c = (long long) std::llround (f * hopA) - No / 2;
                for (int i = 0; i < No; ++i) { const long long j = c + i; buf[(size_t) i] = { j >= 0 && j < nA ? x[(size_t) j] * win[(size_t) i] : 0.0f, 0.0f }; }
                fft (buf);
                double sum = 0;
                for (int b = 1; b < No / 2; ++b)
                {
                    cur[(size_t) b] = (float) std::log1p (100.0 * std::abs (buf[(size_t) b]));
                    const double d = cur[(size_t) b] - prev[(size_t) b];
                    if (d > 0) sum += d;
                }
                onset[(size_t) f] = f > 0 ? sum : 0.0;
                std::swap (prev, cur);
            }
        }

        // ---- 3. Drums herausrechnen (HPSS, weiche Maske)
        double eH = 0, eP = 0;
        {
            constexpr int rt = 8, rf = 8;                         // Median über 17 Bilder / 17 Bins
            std::vector<float> H ((size_t) frames * nb), tmp (64);
            for (int b = 0; b < nb; ++b)
                for (long long f = 0; f < frames; ++f)
                {
                    int c = 0;
                    for (long long g = std::max (0LL, f - rt); g <= std::min (frames - 1, f + rt); ++g) tmp[(size_t) c++] = mag[(size_t) g * nb + b];
                    H[(size_t) f * nb + b] = medianOf (tmp.data(), c);
                }
            if (cancelled()) return res;
            prog (0.35);
            for (long long f = 0; f < frames; ++f)
            {
                float* m = &mag[(size_t) f * nb];
                const float* hh = &H[(size_t) f * nb];
                std::vector<float> row (m, m + nb);
                for (int b = 0; b < nb; ++b)
                {
                    int c = 0;
                    for (int k = std::max (0, b - rf); k <= std::min (nb - 1, b + rf); ++k) tmp[(size_t) c++] = row[(size_t) k];
                    const float P = medianOf (tmp.data(), c);
                    const double h2 = (double) hh[b] * hh[b], p2 = 4.0 * P * P;       // Margin 2
                    const double mk = h2 / (h2 + p2 + 1e-12);
                    eH += row[(size_t) b] * row[(size_t) b] * mk; eP += row[(size_t) b] * row[(size_t) b] * (1 - mk);
                    m[b] = (float) (row[(size_t) b] * mk);
                }
            }
        }
        res.percussive = eP / (eH + eP + 1e-12);
        prog (0.45);

        // ---- Stimmung: Abweichung stabiler Spektralspitzen vom Halbtonraster (Kreismittel)
        {
            double sx = 0, sy = 0;
            for (long long f = 0; f < frames; f += 2)
            {
                const float* m = &mag[(size_t) f * nb];
                for (int b = std::max (2, (int) (100 / binHz)); b < std::min (nb - 2, (int) (2000 / binHz)); ++b)
                {
                    if (! (m[b] > m[b - 1] && m[b] >= m[b + 1] && m[b] > 1e-3)) continue;
                    const double a = m[b - 1], c = m[b], d = m[b + 1];
                    const double den = a - 2 * c + d;
                    const double off = std::abs (den) > 1e-12 ? 0.5 * (a - d) / den : 0.0;
                    const double hz = (b + off) * binHz;
                    const double midi = 69 + 12 * std::log2 (hz / 440.0);
                    const double ph = 2 * kPiC * (midi - std::round (midi));
                    sx += c * std::cos (ph); sy += c * std::sin (ph);
                }
            }
            res.tuningCents = std::atan2 (sy, sx) / (2 * kPiC) * 100.0;
            if (! std::isfinite (res.tuningCents)) res.tuningCents = 0;
        }
        const double fRef = 440.0 * std::pow (2.0, res.tuningCents / 1200.0);

        // ---- Spektrum auf Drittel-Halbtöne (MIDI 24 … 96), lokal normiert
        constexpr int lo = 24, nSemi = 72, nLog = nSemi * 3;
        auto hzOf = [&] (double midi) { return fRef * std::pow (2.0, (midi - 69.0) / 12.0); };
        std::vector<float> L ((size_t) frames * nLog, 0.0f);
        for (long long f = 0; f < frames; ++f)
        {
            const float* m = &mag[(size_t) f * nb];
            float* y = &L[(size_t) f * nLog];
            for (int j = 0; j < nLog; ++j)
            {
                const double midi = lo + (j - 1) / 3.0;            // Bin 1 von 3 liegt genau auf dem Ton
                const double c0 = hzOf (midi - 1.0 / 6.0) / binHz, c1 = hzOf (midi + 1.0 / 6.0) / binHz;
                double v = 0;
                for (int b = (int) std::floor (c0); b <= (int) std::ceil (c1); ++b)
                {
                    if (b < 0 || b + 1 >= nb) continue;
                    v = std::max (v, (double) m[b]);
                }
                if (c1 - c0 < 1.0)                                  // tiefe Töne: zwischen Bins interpolieren
                {
                    const double cb = hzOf (midi) / binHz; const int b = (int) cb; const double fr = cb - b;
                    v = b + 1 < nb ? m[b] * (1 - fr) + m[b + 1] * fr : 0.0;
                }
                y[j] = (float) v;
            }
            // lokale Normierung (gleitend über eine halbe Oktave): Mittel abziehen, durch Streuung teilen
            std::vector<float> z (y, y + nLog);
            constexpr int W = 18;
            for (int j = 0; j < nLog; ++j)
            {
                double s = 0, s2 = 0; int c = 0;
                for (int k = std::max (0, j - W); k <= std::min (nLog - 1, j + W); ++k) { s += z[(size_t) k]; s2 += (double) z[(size_t) k] * z[(size_t) k]; ++c; }
                const double mu = s / c, sd = std::sqrt (std::max (1e-12, s2 / c - mu * mu));
                y[j] = z[(size_t) j] > mu ? (float) ((z[(size_t) j] - mu) / std::pow (sd, 0.5)) : 0.0f;   // halbe Weißung
            }
        }
        prog (0.5);

        // ---- 4. NNLS: Tonaktivität pro Note (MIDI 24 … 95)
        constexpr int nNote = nSemi;
        std::vector<float> Dm ((size_t) nLog * nNote, 0.0f);
        for (int nt = 0; nt < nNote; ++nt)
        {
            double norm = 0;
            for (int h = 1; h <= 20; ++h)
            {
                const double pos = (nt + 12.0 * std::log2 ((double) h)) * 3.0 + 1.0;
                const int j = (int) std::floor (pos); const double fr = pos - j;
                const double a = std::pow (0.6, h - 1);
                if (j >= 0 && j < nLog) Dm[(size_t) j * nNote + nt] += (float) (a * (1 - fr));
                if (j + 1 >= 0 && j + 1 < nLog) Dm[(size_t) (j + 1) * nNote + nt] += (float) (a * fr);
            }
            for (int j = 0; j < nLog; ++j) norm += (double) Dm[(size_t) j * nNote + nt] * Dm[(size_t) j * nNote + nt];
            norm = std::sqrt (norm);
            for (int j = 0; j < nLog; ++j) Dm[(size_t) j * nNote + nt] /= (float) norm;
        }
        std::vector<double> G ((size_t) nNote * nNote, 0.0);
        for (int a = 0; a < nNote; ++a)
            for (int b = 0; b < nNote; ++b)
            {
                double s = 0; for (int j = 0; j < nLog; ++j) s += (double) Dm[(size_t) j * nNote + a] * Dm[(size_t) j * nNote + b];
                G[(size_t) a * nNote + b] = s;
            }
        std::vector<float> act ((size_t) frames * nNote, 0.0f);
        {
            std::vector<double> a ((size_t) nNote, 0.0), bvec ((size_t) nNote), grad ((size_t) nNote);
            for (long long f = 0; f < frames; ++f)
            {
                if ((f & 511) == 0) { if (cancelled()) return res; prog (0.5 + 0.3 * (double) f / frames); }
                const float* y = &L[(size_t) f * nLog];
                double ysum = 0;
                for (int nt = 0; nt < nNote; ++nt)
                {
                    double s = 0; for (int j = 0; j < nLog; ++j) s += (double) Dm[(size_t) j * nNote + nt] * y[j];
                    bvec[(size_t) nt] = s; ysum += s;
                }
                if (ysum <= 1e-9) { std::fill (a.begin(), a.end(), 0.0); continue; }
                for (int it = 0; it < 25; ++it)                     // Koordinatenabstieg mit Warmstart
                    for (int i = 0; i < nNote; ++i)
                    {
                        double g = -bvec[(size_t) i];
                        const double* Gi = &G[(size_t) i * nNote];
                        for (int k = 0; k < nNote; ++k) g += Gi[k] * a[(size_t) k];
                        a[(size_t) i] = std::max (0.0, a[(size_t) i] - g / Gi[i]);
                    }
                for (int nt = 0; nt < nNote; ++nt) act[(size_t) f * nNote + nt] = (float) a[(size_t) nt];
            }
        }
        prog (0.8);

        // ---- 5. Tonklassen: Diskant (Begleitung) und Bass
        std::vector<std::array<float, 12>> tre ((size_t) frames), bas ((size_t) frames);
        std::vector<float> energy ((size_t) frames, 0.0f);
        double meanMelDom = 0; long long melCnt = 0;
        for (long long f = 0; f < frames; ++f)
        {
            const float* a = &act[(size_t) f * nNote];
            std::array<float, 12> t {}, b {};
            // Melodie (lauter Einzelton oben) abschwächen: stärkster Ton über MIDI 60, wenn er die übrigen deutlich überragt
            int top = -1; double topV = 0, rest = 0;
            for (int nt = 60 - lo; nt < nNote; ++nt) { rest += a[nt]; if (a[nt] > topV) { topV = a[nt]; top = nt; } }
            rest -= topV;
            const double dom = topV / (rest + topV + 1e-9);
            if (top >= 0 && topV > 0) { meanMelDom += dom; ++melCnt; }
            for (int nt = 0; nt < nNote; ++nt)
            {
                const int midi = lo + nt;
                double v = a[nt];
                if (nt == top && dom > 0.45) v *= 0.35;
                const double wt = midi < 40 ? 0.0 : (midi < 52 ? (midi - 40) / 12.0 : (midi > 84 ? std::max (0.0, 1 - (midi - 84) / 12.0) : 1.0));
                const double wb = midi > 55 ? 0.0 : std::exp (-0.5 * std::pow ((midi - 38.0) / 9.0, 2));
                t[(size_t) (midi % 12)] += (float) (v * wt);
                b[(size_t) (midi % 12)] += (float) (v * wb);
                energy[(size_t) f] += (float) v;
            }
            tre[(size_t) f] = t; bas[(size_t) f] = b;
        }
        res.melodic = melCnt > 0 ? meanMelDom / melCnt : 0.0;

        // ---- 6. Schläge
        std::vector<double> beats;
        // Onset-Kurve glätten / normieren
        std::vector<double> o = onset;
            {
                std::vector<double> sm ((size_t) frames);
                for (long long f = 0; f < frames; ++f)
                {
                    double s = 0; int c = 0;
                    for (long long g = std::max (0LL, f - 50); g <= std::min (frames - 1, f + 50); ++g) { s += o[(size_t) g]; ++c; }
                    sm[(size_t) f] = s / c;
                }
                double sd = 0; for (long long f = 0; f < frames; ++f) { o[(size_t) f] = std::max (0.0, o[(size_t) f] - sm[(size_t) f]); sd += o[(size_t) f] * o[(size_t) f]; }
                sd = std::sqrt (sd / frames) + 1e-9;
                for (auto& v : o) v /= sd;
            }
        // Raster von außen (DAW): nur benutzen, wenn die Musik wirklich darauf liegt –
        // Onsets auf den Schlägen deutlich stärker als genau dazwischen
        if (opt.gridBeats != nullptr && opt.gridBeats->size() >= 8)
        {
            const auto& g = *opt.gridBeats;
            auto strength = [&] (double shift)
            {
                double s = 0; int c = 0;
                for (size_t i = 0; i + 1 < g.size(); ++i)
                {
                    const double t = g[i] + shift * (g[i + 1] - g[i]);
                    double m = 0;
                    for (long long f = (long long) std::floor (t) - 3; f <= (long long) std::ceil (t) + 3; ++f)
                        if (f >= 0 && f < frames) m = std::max (m, o[(size_t) f]);
                    s += m; ++c;
                }
                return c > 0 ? s / c : 0.0;
            };
            // Achtel dazwischen sind normal (Hi-Hat), Sechzehntel-Lage aber deutlich schwächer; halber Versatz darf nicht stärker sein
            const double on = strength (0.0), half = strength (0.5), off = std::max ({ strength (0.25), strength (0.75), 1e-9 });
            if (on > 1.25 * off && on > 0.8 * half) { beats = g; res.gridUsed = true; }
        }
        if (beats.empty())
        {
            // Tempo: Autokorrelation 50 … 200 BPM, mit Vorliebe um 115 BPM
            double bestP = 50, bestS = -1;
            for (int lag = 30; lag <= 120; ++lag)
            {
                double s = 0; for (long long f = lag; f < frames; ++f) s += o[(size_t) f] * o[(size_t) (f - lag)];
                s /= (double) (frames - lag);
                const double bpm = 6000.0 / lag;
                s *= std::exp (-0.5 * std::pow (std::log2 (bpm / 115.0) / 0.9, 2));
                if (s > bestS) { bestS = s; bestP = lag; }
            }
            {   // Feinjustage mit Parabel
                auto ac = [&] (int lag) { double s = 0; for (long long f = lag; f < frames; ++f) s += o[(size_t) f] * o[(size_t) (f - lag)]; return s / (double) (frames - lag); };
                const int l = (int) bestP; const double a = ac (l - 1), b = ac (l), c = ac (l + 1);
                const double den = a - 2 * b + c;
                if (std::abs (den) > 1e-12) bestP = l + std::clamp (0.5 * (a - c) / den, -0.5, 0.5);
            }
            const double P = bestP;
            res.bpm = 6000.0 / P;
            // dynamische Programmierung (Ellis): Schläge auf starken Onsets, Abstand nahe P
            std::vector<double> score ((size_t) frames), back ((size_t) frames, -1);
            for (long long f = 0; f < frames; ++f)
            {
                double best = 0; long long bi = -1;
                for (long long p = f - (long long) std::round (2 * P); p <= f - (long long) std::round (P / 2); ++p)
                {
                    if (p < 0) continue;
                    const double r = std::log ((double) (f - p) / P);
                    const double s = score[(size_t) p] - 100.0 * r * r;
                    if (bi < 0 || s > best) { best = s; bi = p; }
                }
                score[(size_t) f] = o[(size_t) f] + (bi >= 0 ? best : 0.0);
                back[(size_t) f] = (double) bi;
            }
            long long f = frames - 1; double bs = -1e300;
            for (long long g = std::max (0LL, frames - (long long) (2 * P)); g < frames; ++g) if (score[(size_t) g] > bs) { bs = score[(size_t) g]; f = g; }
            while (f >= 0) { beats.push_back ((double) f); f = (long long) back[(size_t) f]; }
            std::reverse (beats.begin(), beats.end());
        }
        // Schläge auf ganze Aufnahme ausdehnen (Anfang/Ende)
        if (beats.size() >= 2)
        {
            const double p0 = beats[1] - beats[0];
            while (beats.front() - p0 > 0) beats.insert (beats.begin(), beats.front() - p0);
            const double p1 = beats[beats.size() - 1] - beats[beats.size() - 2];
            while (beats.back() + p1 < frames) beats.push_back (beats.back() + p1);
        }
        else { beats.clear(); for (double t = 0; t < frames; t += 50) beats.push_back (t); }
        res.beats = beats;
        // Auswerte-Einheiten: halbe Schläge (Wechsel auch auf der "Und", robust gegen halbes/doppeltes Tempo)
        {
            std::vector<double> u;
            for (size_t i = 0; i + 1 < beats.size(); ++i) { u.push_back (beats[i]); u.push_back (0.5 * (beats[i] + beats[i + 1])); }
            u.push_back (beats.back());
            beats = std::move (u);
        }
        prog (0.85);

        // ---- 7. pro Schlag: Merkmale, Bewertung, Viterbi
        const int nB = (int) beats.size() - 1 + 1;
        std::vector<double> bStart ((size_t) nB), bEnd ((size_t) nB);
        for (int i = 0; i < nB; ++i) { bStart[(size_t) i] = beats[(size_t) i]; bEnd[(size_t) i] = i + 1 < (int) beats.size() ? beats[(size_t) i + 1] : (double) frames; }
        std::vector<std::array<double, 12>> T ((size_t) nB), B ((size_t) nB);
        std::vector<double> E ((size_t) nB, 0.0);
        double eMax = 0;
        for (int i = 0; i < nB; ++i)
        {
            std::array<double, 12> t {}, b {};
            double e = 0, wsum = 0;
            const long long s = (long long) std::floor (bStart[(size_t) i]), en = std::min (frames, (long long) std::ceil (bEnd[(size_t) i]));
            for (long long f = s; f < en; ++f)
            {
                const double pos = (f - bStart[(size_t) i]) / std::max (1.0, bEnd[(size_t) i] - bStart[(size_t) i]);
                const double w = 0.25 + std::sin (kPiC * std::clamp (pos, 0.0, 1.0));   // Mitte des Schlags zählt mehr
                for (int k = 0; k < 12; ++k) { t[(size_t) k] += w * tre[(size_t) f][(size_t) k]; b[(size_t) k] += w * bas[(size_t) f][(size_t) k]; }
                e += w * energy[(size_t) f]; wsum += w;
            }
            if (wsum > 0) { for (auto& v : t) v /= wsum; for (auto& v : b) v /= wsum; e /= wsum; }
            T[(size_t) i] = t; B[(size_t) i] = b; E[(size_t) i] = e; eMax = std::max (eMax, e);
        }
        // Tonart (Krumhansl) über den ganzen Song
        {
            static const double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
            static const double mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
            std::array<double, 12> tot {};
            for (int i = 0; i < nB; ++i) for (int k = 0; k < 12; ++k) tot[(size_t) k] += T[(size_t) i][(size_t) k] + 0.5 * B[(size_t) i][(size_t) k];
            double best = -1e9;
            for (int r = 0; r < 12; ++r)
                for (int mi = 0; mi < 2; ++mi)
                {
                    const double* pr = mi ? mnr : maj;
                    double mx = 0, my = 0; for (int k = 0; k < 12; ++k) { mx += tot[(size_t) k]; my += pr[k]; }
                    mx /= 12; my /= 12;
                    double sxy = 0, sxx = 0, syy = 0;
                    for (int k = 0; k < 12; ++k) { const double a = tot[(size_t) ((k + r) % 12)] - mx, b = pr[k] - my; sxy += a * b; sxx += a * a; syy += b * b; }
                    const double c = sxy / std::sqrt (sxx * syy + 1e-12);
                    if (c > best) { best = c; res.keyTonic = r; res.keyMinor = mi != 0; }
                }
        }
        // Dur-Tonart der Leiter (Moll -> parallele Dur)
        const int keyMaj = res.keyMinor ? (res.keyTonic + 3) % 12 : res.keyTonic;
        auto diatonic = [&] (int root, bool minor) -> bool
        {
            const int d = (root - keyMaj + 12) % 12;
            if (! minor) return d == 0 || d == 5 || d == 7;
            return d == 2 || d == 4 || d == 9;
        };
        // Bewertung: 24 Dreiklänge + N
        constexpr int nS = 25;   // 0..23 Akkorde (root*2+moll), 24 = N
        std::vector<std::array<double, nS>> em ((size_t) nB);
        for (int i = 0; i < nB; ++i)
        {
            const auto& t = T[(size_t) i]; const auto& b = B[(size_t) i];
            double tn = 0; for (double v : t) tn += v * v; tn = std::sqrt (tn) + 1e-12;
            double bsum = 0; for (double v : b) bsum += v;
            const double rel = eMax > 0 ? E[(size_t) i] / eMax : 0.0;
            for (int c = 0; c < 24; ++c)
            {
                const int r = c / 2; const bool mi = (c & 1) != 0;
                const int t3 = (r + (mi ? 3 : 4)) % 12, t5 = (r + 7) % 12, o3 = (r + (mi ? 4 : 3)) % 12;
                double tmpl[12] = {}; tmpl[r] = 1.0; tmpl[t3] = 1.0; tmpl[t5] = 0.8;
                double dot = 0, tm = 0; for (int k = 0; k < 12; ++k) { dot += t[(size_t) k] * tmpl[k]; tm += tmpl[k] * tmpl[k]; }
                double s = dot / (tn * std::sqrt (tm));
                s -= 0.25 * t[(size_t) o3] / tn;                     // falsche Terz deutlich da -> Abzug
                if (bsum > 1e-9)
                {
                    const double br = b[(size_t) r] / bsum, b3 = b[(size_t) t3] / bsum, b5 = b[(size_t) t5] / bsum;
                    s += 0.30 * br + 0.08 * (b3 + b5);
                    s -= 0.10 * (1.0 - br - b3 - b5);                // Bass auf akkordfremdem Ton
                }
                if (diatonic (r, mi)) s += 0.05;
                em[(size_t) i][(size_t) c] = s;
            }
            em[(size_t) i][24] = rel < 0.01 ? 1.0 : (rel < 0.03 ? 0.2 : -1.0);   // N: Stille / kaum Ton
        }
        // Viterbi über alle Schläge
        {
            const double kappa = 14.0, change = 4.5;
            std::vector<std::array<double, nS>> dp ((size_t) nB);
            std::vector<std::array<int8_t, nS>> bp ((size_t) nB);
            for (int c = 0; c < nS; ++c) dp[0][(size_t) c] = kappa * em[0][(size_t) c];
            for (int i = 1; i < nB; ++i)
            {
                int bestPrev = 0; for (int c = 1; c < nS; ++c) if (dp[(size_t) i - 1][(size_t) c] > dp[(size_t) i - 1][(size_t) bestPrev]) bestPrev = c;
                for (int c = 0; c < nS; ++c)
                {
                    const double stay = dp[(size_t) i - 1][(size_t) c];
                    const double chg = dp[(size_t) i - 1][(size_t) bestPrev] - change;
                    if (stay >= chg || bestPrev == c) { dp[(size_t) i][(size_t) c] = stay; bp[(size_t) i][(size_t) c] = (int8_t) c; }
                    else { dp[(size_t) i][(size_t) c] = chg; bp[(size_t) i][(size_t) c] = (int8_t) bestPrev; }
                    dp[(size_t) i][(size_t) c] += kappa * em[(size_t) i][(size_t) c];
                }
            }
            std::vector<int> path ((size_t) nB);
            int c = 0; for (int k = 1; k < nS; ++k) if (dp[(size_t) nB - 1][(size_t) k] > dp[(size_t) nB - 1][(size_t) c]) c = k;
            for (int i = nB - 1; i >= 0; --i) { path[(size_t) i] = c; c = bp[(size_t) i][(size_t) c]; }

            // ---- 8. Akkordart pro Abschnitt
            int i0 = 0;
            while (i0 < nB)
            {
                int i1 = i0; while (i1 + 1 < nB && path[(size_t) i1 + 1] == path[(size_t) i0]) ++i1;
                const int ch = path[(size_t) i0] == 24 ? -1 : path[(size_t) i0];
                int qual = 0;
                if (ch >= 0)
                {
                    const int r = ch / 2; const bool mi = (ch & 1) != 0;
                    std::array<double, 12> t {};
                    for (int i = i0; i <= i1; ++i) for (int k = 0; k < 12; ++k) t[(size_t) k] += T[(size_t) i][(size_t) k];
                    double tn = 0; for (double v : t) tn += v * v; tn = std::sqrt (tn) + 1e-12;
                    // klare Regeln statt Vorlagen: Erweiterungen nur, wenn der Ton eindeutig und deutlich da ist
                    auto at = [&] (int iv) { return t[(size_t) ((r + iv) % 12)]; };
                    const double ra = at (0), th = at (mi ? 3 : 4), oth = at (mi ? 4 : 3), fi = at (7);
                    const double ref = std::max (ra, 1e-9);
                    qual = mi ? qMin : qMaj;
                    if (th < 0.15 * ref && oth < 0.15 * ref)
                    {   // keine Terz zu hören
                        if (at (5) > 0.55 * ref && at (5) > 1.5 * at (2)) qual = qSus4;
                        else if (at (2) > 0.55 * ref && at (2) > 1.5 * at (5)) qual = qSus2;
                        else if (fi > 0.45 * ref) qual = q5;
                    }
                    else if (th > 0.35 * ref)
                    {
                        const double b7 = at (10), m7 = at (11), lvl = 0.75 * std::min (ref, th);
                        if (mi && at (6) > 0.8 * fi && at (6) > 0.5 * ref) qual = qDim;
                        else if (! mi && at (8) > 0.9 * fi && at (8) > 0.5 * ref) qual = qAug;
                        else if (b7 > lvl && b7 > 1.4 * m7) qual = mi ? qMin7 : q7;
                        else if (! mi && m7 > lvl && m7 > 1.4 * b7) qual = qMaj7;
                    }
                }
                const long long f0 = (long long) std::floor (bStart[(size_t) i0]), f1 = std::min (frames, (long long) std::floor (bEnd[(size_t) i1]));
                for (long long f = std::max (0LL, f0); f < f1; ++f) { res.chord[(size_t) f] = (int16_t) ch; res.quality[(size_t) f] = (uint8_t) qual; }
                i0 = i1 + 1;
            }
        }
        prog (1.0);
        return res;
    }

    inline std::string chordLabel (int chord, int quality)
    {
        if (chord < 0) return "N";
        return std::string (rootName (chord / 2)) + qualitySuffix (quality);
    }
}
