// Schneller Test des DSP-Kerns ohne JUCE:  g++ -O2 -std=c++17 dsp_test.cpp -I../Source
#include "KMVocalCompressor.h"
#include <cstdio>
#include <vector>
#include <cmath>

static double rmsDb (const std::vector<float>& v, size_t from)
{
    double s = 0; for (size_t i = from; i < v.size(); ++i) s += v[i] * v[i];
    return km::gainToDb (std::sqrt (s / double (v.size() - from)));
}

static bool finite (const std::vector<float>& v)
{
    for (float x : v) if (! std::isfinite (x)) return false;
    return true;
}

int main()
{
    const double fs = 96000.0; // 2x-Oversampling bei 48 kHz
    const int n = (int) fs * 2;
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("[%s] %s\n", ok ? " OK " : "FAIL", what); if (! ok) ++fails; };

    // Statische Kennlinie
    check (std::abs (km::VocalCompressor::staticGain (-20, 0.0)) < 1e-9, "PUSH 0 % = keine Kompression");
    check (km::VocalCompressor::staticGain (-6, 1.0) < -25, "PUSH 100 % komprimiert stark bei -6 dBFS");

    auto run = [&] (km::VocalCompressor::Params p, double freq, double ampDb, float& grOut)
    {
        km::VocalCompressor c; c.setParams (p); c.prepare (fs);
        std::vector<float> L (n), R (n);
        for (int i = 0; i < n; ++i) L[i] = R[i] = (float) (km::dbToGain (ampDb) * std::sin (2 * km::kPi * freq * i / fs));
        float* ch[2] = { L.data(), R.data() };
        for (int i = 0; i < n; i += 512) { float* b[2] = { ch[0] + i, ch[1] + i }; c.process (b, 2, std::min (512, n - i)); }
        grOut = c.getGainReductionDb();
        return L;
    };

    float gr;
    km::VocalCompressor::Params p;

    p.push = 0.8f; p.mix = 1.0f;
    auto out = run (p, 1000, -6, gr);
    std::printf ("       PUSH 80 %%, 1 kHz @ -6 dBFS: GR = %.1f dB, Out = %.1f dB RMS\n", gr, rmsDb (out, n / 2));
    check (gr > 10 && finite (out), "deutliche Gain Reduction bei 1 kHz");

    float grLow; run (p, 60, -6, grLow);
    std::printf ("       PUSH 80 %%, 60 Hz @ -6 dBFS: GR = %.1f dB\n", grLow);
    check (grLow < gr - 6, "Sidechain-Hochpass: 60 Hz triggert deutlich weniger");

    p.mix = 0.0f; p.gainDb = 0; out = run (p, 1000, -12, gr);
    check (std::abs (rmsDb (out, n / 2) - (-12 - 3.01)) < 0.1, "MIX 0 % = unbearbeitetes Signal");

    p.mix = 1.0f; p.push = 0.5f; p.gainDb = 24; p.body = 1; p.lofi = true;
    out = run (p, 200, 0, gr);
    check (finite (out), "Extremwerte (GAIN +24, BODY 100, LOFI) bleiben stabil");

    // Stille
    p = {}; std::vector<float> z (4096, 0.0f); float* zc[2] = { z.data(), z.data() };
    km::VocalCompressor c; c.setParams (p); c.prepare (fs); c.process (zc, 1, 4096);
    check (finite (z), "Stille -> keine NaNs");

    std::printf ("\n%s\n", fails ? "FEHLER" : "Alle Tests bestanden");
    return fails;
}
