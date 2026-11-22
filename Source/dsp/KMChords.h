// KieseMusic Vocal Push – Akkord-Erkennung (gemeinsam für Harmony Engine und Chord Detector)
// Alle 100 ms ein Fenster von 250 ms: Halbton-Energie per Goertzel (C2..B6), Obertöne herausgerechnet,
// Vergleich mit Dur-/Moll-Dreiklängen (Basston bevorzugt). Wechsel nach 2 bestätigten Fenstern (oder sofort
// bei klarem Wechsel) – und rückwirkend ab dem Zeitpunkt, an dem der neue Akkord zuerst auftauchte.
// Akkord-Code: root * 2 + (moll ? 1 : 0), -1 = kein Akkord.
#pragma once
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <atomic>

namespace km::chords
{
    constexpr double kPiC = 3.14159265358979323846;
    constexpr int kBlockFrames = 10;     // Entscheidung alle 10 Bilder (100 ms)
    constexpr int kWinHalf = 12;         // Fenster ±12 Bilder (≈ 250 ms)

    inline double midiHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }

    struct Detection { int chord = -1; double conf = 0; bool valid = false; std::array<double, 12> chroma {}; };

    // get(k) liefert das Mono-Sample an Position k (Samples); Fenster [a, e)
    template <class Get>
    Detection analyzeWindow (Get&& get, long long a, long long e, double fs)
    {
        Detection d;
        const int step = std::max (1, (int) (fs / 8000.0));
        double en = 0; for (long long k = a; k < e; k += step) { const double v = get (k); en += v * v; }
        en /= std::max (1.0, (double) (e - a) / step);
        if (en <= 1e-7) return d;                                  // ca. -70 dB: nichts zu hören
        std::array<double, 60> amp {};
        const long long nWin = (e - a) / step;
        for (int m = 36; m < 96; ++m)
        {
            const double w = 2.0 * std::cos (2.0 * kPiC * midiHz (m) * step / fs);
            double s1 = 0, s2 = 0; long long j = 0;
            for (long long k = a; k < e; k += step, ++j)
            {
                const double win = 0.5 - 0.5 * std::cos (2.0 * kPiC * (double) j / (double) nWin);
                const double s0 = get (k) * win + w * s1 - s2; s2 = s1; s1 = s0;
            }
            amp[(size_t) (m - 36)] = std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - w * s1 * s2));
        }
        std::array<double, 12> ch {}, bass {};
        double mx = 0; for (double v : amp) mx = std::max (mx, v);
        for (int m = 36; m < 96; ++m)
        {
            double v = amp[(size_t) (m - 36)];
            if (m - 12 >= 36) v -= 0.45 * amp[(size_t) (m - 48)];     // Oktave darüber stammt oft vom Grundton
            if (m - 19 >= 36) v -= 0.30 * amp[(size_t) (m - 55)];     // Quinte darüber ebenso
            v = std::max (0.0, v);
            if (v < 0.05 * mx) continue;                               // Rauschen / Schlagzeug-Teppich ignorieren
            ch[(size_t) (m % 12)] += v;
            if (m < 55) bass[(size_t) (m % 12)] += v;
        }
        double cm = 0; for (double v : ch) cm = std::max (cm, v);
        double bm = 0; for (double v : bass) bm = std::max (bm, v);
        if (cm <= 0) return d;
        for (auto& v : ch) v /= cm;
        d.chroma = ch; d.valid = true;
        double best = -9, second = -9; int det = -1;
        for (int r = 0; r < 12; ++r)
            for (int mi = 0; mi < 2; ++mi)
            {
                const int t3 = (r + (mi ? 3 : 4)) % 12, t5 = (r + 7) % 12, o3 = (r + (mi ? 4 : 3)) % 12;
                double other = 0; for (int i = 0; i < 12; ++i) if (i != r && i != t3 && i != t5) other += ch[(size_t) i];
                double v = 1.0 * ch[(size_t) r] + 0.9 * ch[(size_t) t3] + 0.7 * ch[(size_t) t5] - 0.25 * other - 0.5 * ch[(size_t) o3];
                if (bm > 0) v += 0.35 * bass[(size_t) r] / bm;         // Basston = Grundton bevorzugt
                if (v > best) { second = best; best = v; det = r * 2 + mi; } else if (v > second) second = v;
            }
        d.conf = best - second;
        d.chord = ch[(size_t) (det / 2)] >= 0.25 ? det : -1;           // Grundton muss wirklich klingen
        return d;
    }

    // Entscheidung mit kurzer Bestätigung; write(frame, chord) schreibt das Ergebnis pro Bild
    struct Decider
    {
        int cur = -1, cand = -1, candCnt = 0, hold = 0; long long candStart = 0;
        void reset() { cur = -1; cand = -1; candCnt = 0; hold = 0; candStart = 0; }
        template <class Write>
        void step (const Detection& d, long long b0, long long minFrame, Write&& write)
        {
            if (d.chord < 0) { if (++hold > 20) cur = -1; }            // nach 2 s ohne Akkord: keiner
            else
            {
                hold = 0;
                if (d.chord == cur) candCnt = 0;
                else
                {
                    if (d.chord != cand) { cand = d.chord; candCnt = 0; candStart = b0; }
                    if (++candCnt >= 2 || cur < 0 || d.conf > 0.6)
                    {
                        cur = d.chord; candCnt = 0;
                        for (long long f = std::max (candStart, minFrame); f < b0; ++f) write (f, cur);
                    }
                }
            }
            for (long long f = b0; f < b0 + kBlockFrames; ++f) write (f, cur);
        }
    };

    // ganze Aufnahme auf einmal (Chord Detector): ein Akkord pro Bild (hop Samples)
    inline std::vector<int16_t> detectOffline (const float* mono, long long n, double fs, int hop,
                                               const std::atomic<bool>* cancel = nullptr, float* progress = nullptr)
    {
        const long long frames = n / hop + 1;
        std::vector<int16_t> out ((size_t) frames, (int16_t) -1);
        Decider dec;
        auto get = [&] (long long k) -> double { return k >= 0 && k < n ? mono[k] : 0.0; };
        for (long long b0 = 0; b0 < frames; b0 += kBlockFrames)
        {
            if (cancel != nullptr && cancel->load()) break;
            const long long a = (b0 + kBlockFrames / 2 - kWinHalf) * hop, e = (b0 + kBlockFrames / 2 + kWinHalf) * hop;
            const auto d = analyzeWindow (get, a, e, fs);
            dec.step (d, b0, 0, [&] (long long f, int c) { if (f >= 0 && f < frames) out[(size_t) f] = (int16_t) c; });
            if (progress != nullptr) *progress = (float) ((double) b0 / (double) frames);
        }
        if (progress != nullptr) *progress = 1.0f;
        return out;
    }

    inline const char* rootName (int r) { static const char* nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return nn[((r % 12) + 12) % 12]; }
}
