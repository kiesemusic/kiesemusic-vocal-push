// Test der DSP-Kette ohne JUCE:
//   g++ -O2 -std=c++17 dsp_test.cpp -I../Source/dsp -o dsp_test && ./dsp_test
#include "KMVocalChain.h"
#include <cstdio>
#include <vector>
#include <cmath>
#include <functional>

using namespace km;
static const double fsCore = 96000.0, fsPost = 48000.0;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("[%s] %s\n", ok ? " OK " : "FAIL", what); if (! ok) ++fails; }

struct Buf { std::vector<float> L, R; };
using Sig = std::function<double (int)>;

static Buf makeBuf (Sig s, int n) { Buf b { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) }; for (int i = 0; i < n; ++i) b.L[(size_t) i] = b.R[(size_t) i] = (float) s (i); return b; }

static Buf runCore (ChainParams p, Sig sig, int n, ChainMeters* mOut = nullptr, CoreChain* keep = nullptr)
{
    CoreChain local; CoreChain& c = keep ? *keep : local;
    c.prepare (fsCore); c.setParams (p);
    auto b = makeBuf (sig, n); ChainMeters m;
    for (int i = 0; i < n; i += 256) { float* ch[2] = { b.L.data() + i, b.R.data() + i }; c.process (ch, 2, std::min (256, n - i), m); }
    if (mOut) *mOut = m;
    return b;
}
static Buf runPost (ChainParams p, Sig sig, int n, ChainMeters* mOut = nullptr, PostChain* keep = nullptr)
{
    PostChain local; PostChain& c = keep ? *keep : local;
    c.prepare (fsPost); c.setParams (p);
    auto b = makeBuf (sig, n); ChainMeters m;
    for (int i = 0; i < n; i += 256) { float* ch[2] = { b.L.data() + i, b.R.data() + i }; c.process (ch, 2, std::min (256, n - i), m); }
    if (mOut) *mOut = m;
    return b;
}

static bool finite (const Buf& b) { for (float x : b.L) if (! std::isfinite (x)) return false; for (float x : b.R) if (! std::isfinite (x)) return false; return true; }
static double rmsDb (const std::vector<float>& v, size_t a, size_t e) { double s = 0; for (size_t i = a; i < e; ++i) s += v[i] * (double) v[i]; return gainToDb (std::sqrt (s / double (e - a))); }
static double peakOf (const std::vector<float>& v, size_t a = 0, size_t e = 0) { if (! e) e = v.size(); double m = 0; for (size_t i = a; i < e; ++i) m = std::max (m, (double) std::abs (v[i])); return m; }
static double dft (const std::vector<float>& v, size_t a, size_t len, double f, double fs)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < len; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * kPi * i / len); re += w * v[a + i] * std::cos (2 * kPi * f * i / fs); im += w * v[a + i] * std::sin (2 * kPi * f * i / fs); }
    return std::sqrt (re * re + im * im);
}
static double thd (const std::vector<float>& v, size_t a, size_t len, double f0, double fs)
{
    const double h1 = dft (v, a, len, f0, fs); double hs = 0;
    for (int k = 2; k <= 10; ++k) { const double m = dft (v, a, len, f0 * k, fs); hs += m * m; }
    return 100.0 * std::sqrt (hs) / h1;
}
// "Gesangsartiges" Signal mit Obertönen, Grundton f
static Sig voice (double f, double fs, double amp = 0.3)
{
    return [=] (int i) { double s = 0; for (int k = 1; k <= 12; ++k) s += std::sin (2 * kPi * f * k * i / fs) / k; return amp * s * 0.6; };
}

int main()
{
    // ---------------- CORE ----------------
    const int nC = (int) (fsCore * 2);
    auto sineC = [] (double f, double db) { return [=] (int i) { return dbToGain (db) * std::sin (2 * kPi * f * i / fsCore); }; };

    check (std::abs (PushCompressor::downGain (-20, 0.0)) < 1e-9 && PushCompressor::upGain (-40, 0.0) == 0.0, "PUSH 0 %: keine Kompression");
    {
        ChainParams p; p.push = 1.0f;
        auto voc = [] (int i) { const double env = 0.5 + 0.45 * std::sin (2 * kPi * 1.3 * i / fsCore); return env * 0.5 * std::sin (2 * kPi * 220 * i / fsCore); };
        auto b = runCore (p, voc, nC);
        const size_t q = (size_t) (fsCore / 1.3 / 4), loudA = (size_t) (fsCore / 1.3), quietA = loudA + 2 * q;
        const double span = std::abs (rmsDb (b.L, loudA + q / 2, loudA + q) - rmsDb (b.L, quietA + q / 2, quietA + q));
        std::printf ("       PUSH 100: 26 dB Eingangsspanne -> %.1f dB\n", span);
        check (finite (b) && span < 8.0, "PUSH 100 macht Vocals sehr dicht");
        auto t = runCore (p, sineC (220, -10), nC);
        const double d = thd (t.L, (size_t) fsCore, 32768, 220, fsCore);
        std::printf ("       PUSH 100 THD = %.3f %%\n", d);
        check (d < 0.5, "PUSH 100 bleibt clean");
    }
    {
        ChainParams p; p.mix = 0;
        CoreChain c; auto b = runCore (p, sineC (440, -12), nC, nullptr, &c);
        const int lat = c.latencySamples(); auto ref = sineC (440, -12); double err = 0;
        for (int i = lat + 1000; i < nC; ++i) err = std::max (err, std::abs (b.L[(size_t) i] - ref (i - lat)));
        check (err < 1e-4, "Dry-Pfad latenzrichtig");
    }
    {   // Rider: leise/laut wechselnde Silben
        auto syll = [] (int i) { const bool loud = ((i / (int) (0.25 * fsCore)) % 2) == 0; return (loud ? 0.5 : 0.05) * std::sin (2 * kPi * 300 * i / fsCore); };
        ChainParams p; p.push = 0; p.lift = 1; p.tame = 1;
        auto b = runCore (p, syll, nC * 2);
        ChainParams q; q.push = 0;
        auto ref = runCore (q, syll, nC * 2);
        const size_t s = (size_t) (0.25 * fsCore);
        const double spanIn  = rmsDb (ref.L, 8 * s + s / 2, 9 * s) - rmsDb (ref.L, 9 * s + s / 2, 10 * s);
        const double spanOut = rmsDb (b.L, 8 * s + s / 2, 9 * s) - rmsDb (b.L, 9 * s + s / 2, 10 * s);
        std::printf ("       Rider (Lift+Tame 100): Silben-Spanne %.1f dB -> %.1f dB\n", spanIn, spanOut);
        check (spanOut < spanIn - 8.0, "Rider gleicht Silben an");
    }
    {   // De-Esser
        ChainParams p; p.push = 0; p.deess = 1;  auto b = runCore (p, sineC (7000, -10), nC);
        ChainParams q; q.push = 0;               auto r = runCore (q, sineC (7000, -10), nC);
        const double red = rmsDb (r.L, nC / 2, nC) - rmsDb (b.L, nC / 2, nC);
        std::printf ("       De-Esser: -%.1f dB\n", red);
        check (red > 4.0, "De-Esser greift");
    }
    {   // De-Harsh
        ChainMeters m; ChainParams h; h.push = 0; h.deharsh = 1.0f;
        auto res = [] (int i) { return 0.05 * std::sin (2 * kPi * 400 * i / fsCore) + 0.2 * std::sin (2 * kPi * 3500 * i / fsCore) + 0.02 * std::sin (2 * kPi * 6000 * i / fsCore); };
        runCore (h, res, nC, &m);
        float mx = 0; for (float c : m.harshCuts) mx = std::max (mx, c);
        std::printf ("       De-Harsh 100 %%: stärkster Cut %.1f dB\n", mx);
        check (mx > 8.0, "De-Harsh greift kräftig");
    }
    {   // De-Reverb: Silbe + künstlicher Hallschwanz
        auto wet = [] (int i) { const double t = i / fsCore; const double ph = std::fmod (t, 0.5); const double burst = ph < 0.08 ? 1.0 : 0.25 * std::exp (-(ph - 0.08) / 0.15);
                                return 0.4 * burst * std::sin (2 * kPi * 600 * i / fsCore + 0.7 * std::sin (2 * kPi * 3 * t)); };
        ChainParams p; p.push = 0; p.dereverb = 1; auto b = runCore (p, wet, nC);
        ChainParams q; q.push = 0;               auto r = runCore (q, wet, nC);
        const size_t a = (size_t) (1.15 * fsCore), e = (size_t) (1.4 * fsCore);
        const double tailRed = rmsDb (r.L, a, e) - rmsDb (b.L, a, e);
        const double headRed = rmsDb (r.L, (size_t) (1.01 * fsCore), (size_t) (1.07 * fsCore)) - rmsDb (b.L, (size_t) (1.01 * fsCore), (size_t) (1.07 * fsCore));
        std::printf ("       De-Reverb: Hallschwanz -%.1f dB, Direktschall -%.1f dB\n", tailRed, headRed);
        check (tailRed > 6.0 && headRed < 3.0, "De-Reverb nimmt Raum raus, Direktschall bleibt");
    }
    {   // Body bipolar
        ChainParams p; p.push = 0; p.body = -1; auto b = runCore (p, sineC (260, -12), nC);
        ChainParams q; q.push = 0;              auto r = runCore (q, sineC (260, -12), nC);
        const double red = rmsDb (r.L, nC / 2, nC) - rmsDb (b.L, nC / 2, nC);
        std::printf ("       BODY -100 bei 260 Hz: -%.1f dB\n", red);
        check (red > 5.0, "BODY negativ entfernt Boxiness");
    }
    {
        bool ok = true;
        for (int t = 0; t < Saturator::NumTypes; ++t) { ChainParams p; p.satType = t; p.satAmt = 1; ok = ok && finite (runCore (p, sineC (300, 0), nC / 2)); }
        check (ok, "Sättigung: 5 Algorithmen inkl. POP EDGE stabil");
    }
    for (int t = 1; t < Lofi::NumTypes; ++t)
    {
        ChainParams p; p.lofiOn = true; p.lofiType = t - 1; p.lofiAmt = 1;
        auto b = runCore (p, voice (200, fsCore, 0.4), nC);
        char msg[64]; std::snprintf (msg, sizeof msg, "LOFI-Typ %d stabil (Peak %.2f)", t, peakOf (b.L));
        check (finite (b) && peakOf (b.L) < 4.0, msg);
    }

    // ---------------- POST / CREATIVE ----------------
    const int nP = (int) (fsPost * 3);
    {
        PitchTracker pt; pt.prepare (fsPost); auto s = voice (147, fsPost);
        for (int i = 0; i < (int) fsPost; ++i) pt.push (s (i));
        std::printf ("       Pitch-Tracker: 147 Hz erkannt als %.1f Hz (voiced=%d)\n", pt.f0, (int) pt.voiced);
        check (pt.voiced && std::abs (pt.f0 - 147) < 2.0, "Tonhöhenerkennung genau");
    }
    auto layerAt = [&] (const Buf& b, double f)
    {
        const size_t a = (size_t) (1.5 * fsPost), len = 16384;
        return dft (b.L, a, len, f, fsPost) + dft (b.R, a, len, f, fsPost);
    };
    auto fx = [] (int i, float v) { ChainParams p; p.limiter = false; p.creative.level[(size_t) i] = v; return p; };
    {
        auto b = runPost (fx (cfOctave, 1), voice (220, fsPost), nP);
        auto r = runPost (fx (cfOctave, 0), voice (220, fsPost), nP);
        const double withSub = layerAt (b, 110), without = layerAt (r, 110);
        const double hiAdd = rmsDb (b.L, nP / 2, nP) - rmsDb (r.L, nP / 2, nP);
        std::printf ("       Warm Octave: Pegel bei 110 Hz %.1f dB über Original\n", gainToDb (withSub / (without + 1e-9)));
        check (finite (b) && withSub > without * 10.0 && hiAdd > 0.3, "Warm Octave erzeugt die tiefe Oktave");
    }
    {
        auto sig = [] (int i) { return 0.3 * std::sin (2 * kPi * 196 * i / fsPost) + 0.1 * std::sin (2 * kPi * 588 * i / fsPost); };
        auto b = runPost (fx (cfChoir, 1), sig, nP); auto r = runPost (fx (cfChoir, 0), sig, nP);
        const double up = layerAt (b, 392), ref = layerAt (r, 392);
        std::printf ("       Kinderchor: Pegel bei 392 Hz %.1f dB über Original\n", gainToDb (up / (ref + 1e-9)));
        check (finite (b) && up > ref * 10.0, "Kinderchor singt eine Oktave höher");
    }
    for (int i : { (int) cfDouble, (int) cfWhisper, (int) cfStadium, (int) cfHum })
    {
        auto b = runPost (fx (i, 1), voice (180, fsPost), nP);
        auto r = runPost (fx (i, 0), voice (180, fsPost), nP);
        double sd = 0, sm = 0; for (int k = nP / 2; k < nP; ++k) { sd += std::pow (b.L[(size_t) k] - b.R[(size_t) k], 2); sm += std::pow (b.L[(size_t) k] + b.R[(size_t) k], 2); }
        double diff = 0; for (int k = nP / 2; k < nP; ++k) diff += std::abs (b.L[(size_t) k] - r.L[(size_t) k]);
        char msg[96]; std::snprintf (msg, sizeof msg, "Creative %d stabil, hörbar und breit (Side/Mid %.2f)", i, std::sqrt (sd / sm));
        check (finite (b) && diff > 1.0 && sd > 0.001 * sm, msg);
    }
    {   // Infinite Pad / Shimmer: langer Ausklang nach Gesangsende
        auto sig = [] (int i) { return i < (int) (1.0 * fsPost) ? 0.3 * std::sin (2 * kPi * 262 * i / fsPost) : 0.0; };
        auto pd = runPost (fx (cfPad, 1), sig, (int) (fsPost * 5));
        const double tail = rmsDb (pd.L, (size_t) (4.0 * fsPost), (size_t) (4.5 * fsPost));
        std::printf ("       Infinite Pad: 3 s nach Gesangsende %.1f dB\n", tail);
        check (finite (pd) && tail > -45.0, "Infinite Pad zieht sich sehr lange");
        auto sh = runPost (fx (cfShimmer, 1), sig, (int) (fsPost * 4));
        const size_t a0 = (size_t) (2.9 * fsPost);
        const double oct = dft (sh.L, a0, 16384, 524, fsPost) + dft (sh.L, a0, 16384, 1048, fsPost), fund = dft (sh.L, a0, 16384, 262, fsPost);
        std::printf ("       Shimmer: Oktaven/Grundton im Ausklang %.1f dB\n", gainToDb (oct / (fund + 1e-9)));
        check (finite (sh) && oct > fund * 0.2 && peakOf (sh.L) < 3.0, "Shimmer steigt eine Oktave nach oben");
    }
    {   // Reverse Delay: Ausgang erst nach dem Wort
        auto sig = [] (int i) { return (i >= (int) fsPost && i < (int) (1.2 * fsPost)) ? 0.4 * std::sin (2 * kPi * 330 * i / fsPost) : 0.0; };
        ChainParams p = fx (cfRevDelay, 1); p.creative.reverseDiv = 1; p.creative.bpm = 120;
        auto b = runPost (p, sig, (int) (fsPost * 3));
        ChainParams q = fx (cfRevDelay, 0); auto r = runPost (q, sig, (int) (fsPost * 3));
        double after = 0; for (int k = (int) (1.3 * fsPost); k < (int) (2.2 * fsPost); ++k) after += std::abs (b.L[(size_t) k] - r.L[(size_t) k]);
        double before = 0; for (int k = 0; k < (int) (0.99 * fsPost); ++k) before += std::abs (b.L[(size_t) k] - r.L[(size_t) k]);
        std::printf ("       Reverse Delay: Energie nach Wort %.2f, davor %.4f\n", after, before);
        check (finite (b) && after > 1.0 && before < 1e-3, "Reverse Delay spielt rückwärts nach dem Wort, keine Latenz");
    }
    {
        ChainParams p; p.limiter = false; p.dlyOn = true; p.dlyType = TempoDelay::PingPong; p.dlyMix = 1; p.dlyDuck = 0; p.dlyFb = 0.5f; p.dlyWidth = 0.0f;
        auto b = runPost (p, [] (int i) { return (i >= 1000 && i < 1100) ? 0.5 : 0.0; }, nP);
        double sd = 0; for (int i = 3000; i < nP; ++i) sd += std::abs (b.L[(size_t) i] - b.R[(size_t) i]);
        check (sd < 1e-3, "Delay-Width 0 = mono");
    }
    {
        ChainParams p; p.dlyOn = p.revOn = true; p.creative.level.fill (1.0f);
        auto b = runPost (p, voice (200, fsPost, 0.9), nP);
        std::printf ("       Alles an: Peak %.3f\n", peakOf (b.L));
        check (finite (b) && peakOf (b.L) <= dbToGain (-0.5) + 1e-6, "Limiter hält -0,5 dBFS");
    }

    std::printf ("\n%s\n", fails ? "FEHLER" : "Alle Tests bestanden");
    return fails;
}
