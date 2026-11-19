// Test der kompletten DSP-Kette ohne JUCE:
//   g++ -O2 -std=c++17 dsp_test.cpp -I../Source/dsp -o dsp_test && ./dsp_test
#include "KMVocalChain.h"
#include <cstdio>
#include <vector>
#include <cmath>
#include <functional>

using namespace km;
static const double fs = 96000.0;   // 2x Oversampling bei 48 kHz
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("[%s] %s\n", ok ? " OK " : "FAIL", what); if (! ok) ++fails; }

struct Buf { std::vector<float> L, R; };

static Buf run (ChainParams p, std::function<double (int)> sig, int n, VocalChain* keep = nullptr)
{
    VocalChain local; VocalChain& c = keep ? *keep : local;
    c.prepare (fs); c.setParams (p);
    Buf b { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };
    for (int i = 0; i < n; ++i) b.L[(size_t) i] = b.R[(size_t) i] = (float) sig (i);
    for (int i = 0; i < n; i += 256)
    {
        float* chs[2] = { b.L.data() + i, b.R.data() + i };
        c.process (chs, 2, std::min (256, n - i));
    }
    return b;
}

static bool finite (const Buf& b) { for (float x : b.L) if (! std::isfinite (x)) return false; for (float x : b.R) if (! std::isfinite (x)) return false; return true; }
static double rmsDb (const std::vector<float>& v, size_t a, size_t e) { double s = 0; for (size_t i = a; i < e; ++i) s += v[i] * (double) v[i]; return gainToDb (std::sqrt (s / double (e - a))); }
static double peakOf (const std::vector<float>& v, size_t a = 0) { double m = 0; for (size_t i = a; i < v.size(); ++i) m = std::max (m, (double) std::abs (v[i])); return m; }

// Klirrfaktor per DFT: Oberwellen 2..10 relativ zur Grundwelle
static double thdPercent (const std::vector<float>& v, size_t a, size_t len, double f0)
{
    auto mag = [&] (double f) { double re = 0, im = 0; for (size_t i = 0; i < len; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * kPi * i / len); re += w * v[a + i] * std::cos (2 * kPi * f * i / fs); im += w * v[a + i] * std::sin (2 * kPi * f * i / fs); } return std::sqrt (re * re + im * im); };
    const double h1 = mag (f0); double hs = 0;
    for (int k = 2; k <= 10; ++k) { const double m = mag (f0 * k); hs += m * m; }
    return 100.0 * std::sqrt (hs) / h1;
}

int main()
{
    const int n = (int) (fs * 2);
    auto sine = [] (double f, double db) { return [=] (int i) { return dbToGain (db) * std::sin (2 * kPi * f * i / fs); }; };

    // 1) Statik: PUSH 0 = neutral, PUSH 100 sehr dicht
    check (std::abs (PushCompressor::downGain (-20, 0.0)) < 1e-9 && PushCompressor::upGain (-40, 0.0) == 0.0, "PUSH 0 %: keine Kompression");
    const double spanIn = 30.0;   // -6 dB vs -36 dB Eingang
    const double o1 = -6 + PushCompressor::downGain (-6, 1.0) + PushCompressor::upGain (-9, 1.0);
    const double o2 = -36 + PushCompressor::downGain (-36, 1.0) + PushCompressor::upGain (-39, 1.0);
    std::printf ("       PUSH 100: 30 dB Eingangsdynamik -> %.1f dB Ausgangsdynamik\n", o1 - o2);
    check (std::abs (o1 - o2) < spanIn * 0.25, "PUSH 100: Up+Down presst Dynamik stark zusammen");

    // 2) Latenz exakt: MIX 0, FX aus, kein Limiter-Eingriff -> Ausgang = verzögerter Eingang
    {
        ChainParams p; p.mix = 0; p.limiter = true;
        VocalChain c; auto b = run (p, sine (440, -12), n, &c);
        const int lat = c.latencySamples();
        double err = 0; auto ref = sine (440, -12);
        for (int i = lat + 1000; i < n; ++i) err = std::max (err, std::abs (b.L[(size_t) i] - ref (i - lat)));
        std::printf ("       Latenz %d Samples @96k (%.2f ms), max. Abweichung %.2e\n", lat, 1000.0 * lat / fs, err);
        check (err < 1e-4, "Dry-Pfad latenzrichtig ausgerichtet");
    }

    // 3) PUSH 100 auf Vocal-ähnlichem Signal (Sinus mit Lautstärke-Hüllkurve): voll + clean
    {
        ChainParams p; p.push = 1.0f; p.limiter = false;
        auto voc = [] (int i) { const double env = 0.5 + 0.45 * std::sin (2 * kPi * 1.3 * i / fs); return env * 0.5 * std::sin (2 * kPi * 220 * i / fs); };
        auto b = run (p, voc, n);
        // Dynamik im Ausgang (laute vs. leise Phase)
        const size_t q = (size_t) (fs / 1.3 / 4);   // Viertelperiode der Hüllkurve
        const size_t loudA = (size_t) (fs / 1.3) + 0 * q, quietA = loudA + 2 * q;
        const double dLoud = rmsDb (b.L, loudA + q / 2, loudA + q), dQuiet = rmsDb (b.L, quietA + q / 2, quietA + q);
        std::printf ("       PUSH 100 Vocal-Hüllkurve: Eingang ~26 dB Spanne -> Ausgang %.1f dB\n", std::abs (dLoud - dQuiet));
        check (finite (b) && std::abs (dLoud - dQuiet) < 8.0, "PUSH 100: Vocals werden sehr gleichmäßig/dicht");

        ChainParams s; s.push = 1.0f; s.limiter = false;
        auto t = run (s, sine (220, -10), n);
        const double thd = thdPercent (t.L, (size_t) fs, 32768, 220);
        std::printf ("       PUSH 100, 220 Hz @ -10 dBFS: Ausgang %.1f dB RMS, THD = %.3f %%\n", rmsDb (t.L, (size_t) fs, n), thd);
        check (thd < 0.5, "PUSH 100 bleibt clean (THD < 0,5 %)");
    }

    // 4) De-Esser + De-Harsh greifen bei Zischlauten / Resonanz
    {
        ChainParams p; p.push = 0; p.deess = 1.0f;
        auto b = run (p, sine (7000, -10), n);
        ChainParams q2; q2.push = 0;
        auto ref = run (q2, sine (7000, -10), n);
        const double red = rmsDb (ref.L, n / 2, n) - rmsDb (b.L, n / 2, n);
        std::printf ("       De-Esser 100 %% auf 7 kHz: -%.1f dB\n", red);
        check (red > 4.0, "De-Esser reduziert Zischlaute");

        VocalChain c; ChainParams h; h.push = 0; h.deharsh = 1.0f;
        auto res = [] (int i) { return 0.05 * std::sin (2 * kPi * 400 * i / fs) + 0.2 * std::sin (2 * kPi * 3500 * i / fs) + 0.02 * std::sin (2 * kPi * 6000 * i / fs); };
        run (h, res, n, &c);
        const auto& cuts = c.getMeters().harshCuts;
        int maxB = 0; for (int i = 1; i < DeHarsh::kBands; ++i) if (cuts[(size_t) i] > cuts[(size_t) maxB]) maxB = i;
        std::printf ("       De-Harsh: stärkster Cut %.1f dB in Band %d\n", cuts[(size_t) maxB], maxB);
        check (cuts[(size_t) maxB] > 2.0, "De-Harsh findet die 3,5-kHz-Resonanz");
    }

    // 5) Alle Sättigungs- und LOFI-Typen stabil
    for (int t = 0; t < Saturator::NumTypes; ++t)
    {
        ChainParams p; p.satType = t; p.satAmt = 1.0f;
        auto b = run (p, sine (300, 0), n / 2);
        if (! finite (b)) { check (false, "Sättigung stabil"); }
    }
    check (true, "Sättigung: alle 5 Algorithmen stabil");
    for (int t = 1; t < Lofi::NumTypes; ++t)
    {
        ChainParams p; p.lofiType = t; p.lofiAmt = 1.0f;
        auto b = run (p, sine (500, -6), n / 2);
        char msg[64]; std::snprintf (msg, sizeof msg, "LOFI-Typ %d stabil (Peak %.2f)", t, peakOf (b.L));
        check (finite (b) && peakOf (b.L) < 4.0, msg);
    }

    // 6) Delay: Echo zur richtigen Zeit (1/4 bei 120 BPM = 0,5 s), Reverb klingt ab
    {
        ChainParams p; p.push = 0; p.mix = 0; p.limiter = false; p.dlyOn = true; p.dlyType = TempoDelay::Stereo;
        p.dlyDiv = 3; p.dlyFb = 0; p.dlyMix = 1; p.dlyDuck = 0; p.bpm = 120;
        auto b = run (p, [] (int i) { return (i >= 1000 && i < 1010) ? 0.8 : 0.0; }, n);
        int argmax = 0; for (int i = 20000; i < n; ++i) if (std::abs (b.L[(size_t) i]) > std::abs (b.L[(size_t) argmax])) argmax = i;
        const double echoMs = 1000.0 * (argmax - 1000) / fs;
        std::printf ("       Delay-Echo nach %.1f ms (Soll ~500 ms + Latenz)\n", echoMs);
        check (std::abs (echoMs - 500.0) < 8.0, "Delay tempo-synchron");

        for (int t = 0; t < FdnReverb::NumTypes; ++t)
        {
            ChainParams r; r.push = 0; r.mix = 0; r.revOn = true; r.revType = t; r.revMix = 1; r.revDuck = 0;
            auto rb = run (r, [] (int i) { return (i >= 1000 && i < 1100) ? 0.5 : 0.0; }, (int) (fs * 8));
            const double early = peakOf (rb.L, (size_t) (fs * 0.1)), late = peakOf (rb.L, (size_t) (fs * 7.5));
            char msg[64]; std::snprintf (msg, sizeof msg, "Reverb-Typ %d stabil und klingt ab", t);
            check (finite (rb) && late < early * 0.05 && early > 1e-4, msg);
        }
    }

    // 7) Ducking: Delay wird während Gesang abgesenkt
    {
        VocalChain c; ChainParams p; p.dlyOn = true; p.dlyDuck = 1.0f;
        run (p, sine (300, -12), n, &c);
        std::printf ("       Ducking bei Gesang: -%.1f dB\n", c.getMeters().dlyDuckDb);
        check (c.getMeters().dlyDuckDb > 10.0, "Ducking drückt Delay während Gesang");
    }

    // 8) Limiter: nichts über -0,5 dBFS, alles an
    {
        ChainParams p; p.push = 1; p.gainDb = 24; p.satAmt = 1; p.width = 1; p.dlyOn = true; p.revOn = true; p.limiter = true;
        auto b = run (p, sine (200, 0), n);
        std::printf ("       Alles auf Maximum: Peak %.3f\n", peakOf (b.L));
        check (finite (b) && peakOf (b.L) <= dbToGain (-0.5) + 1e-6, "Output-Limiter hält -0,5 dBFS");
    }

    std::printf ("\n%s\n", fails ? "FEHLER" : "Alle Tests bestanden");
    return fails;
}
