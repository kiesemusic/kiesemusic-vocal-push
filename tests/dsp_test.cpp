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
        // Lookahead: direkt am Anfang einer lauten Silbe kein Überschwinger
        const int lat = (int) std::round (InputRider::kLookMs * 0.001 * fsCore);
        CoreChain cc; cc.prepare (fsCore);
        const size_t on = 10 * s + (size_t) lat + (size_t) cc.compLatency();   // laute Silbe beginnt (inkl. Latenz)
        const double first = rmsDb (b.L, on, on + (size_t) (0.01 * fsCore)), later = rmsDb (b.L, on + (size_t) (0.1 * fsCore), on + (size_t) (0.2 * fsCore));
        std::printf ("       Rider-Lookahead: erste 10 ms %.1f dB vs. später %.1f dB\n", first, later);
        check (first < later + 3.0, "Rider greift schon vor der lauten Silbe (Lookahead)");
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
    {   // LOFI an, 0 % = Original
        ChainParams p; p.push = 0; p.lofiOn = true; p.lofiType = 0; p.lofiAmt = 0;
        auto b = runCore (p, sineC (200, -12), nC); ChainParams q; q.push = 0; auto r = runCore (q, sineC (200, -12), nC);
        double err = 0; for (int k = nC / 2; k < nC; ++k) err = std::max (err, (double) std::abs (b.L[(size_t) k] - r.L[(size_t) k]));
        check (err < 1e-4, "LOFI bei 0 % klingt wie aus");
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
    {   // Warm Octave: tiefe Oktave, breit, exakt auf der (verzögerten) Originalspur
        PostChain c; auto b = runPost (fx (cfOctave, 1), voice (220, fsPost), nP, nullptr, &c);
        auto r = runPost (fx (cfOctave, 0), voice (220, fsPost), nP);
        const double withSub = layerAt (b, 110), without = layerAt (r, 110);
        std::printf ("       Warm Octave: Pegel bei 110 Hz %.1f dB über Original, Latenz %.1f ms\n", gainToDb (withSub / (without + 1e-9)), 1000.0 * c.latencySamples() / fsPost);
        check (finite (b) && withSub > without * 10.0, "Warm Octave erzeugt die tiefe Oktave");
        // Breite: Unteroktave links/rechts verschieden
        double sd = 0, sm = 0; for (int k = nP / 2; k < nP; ++k) { sd += std::pow (b.L[(size_t) k] - b.R[(size_t) k], 2); sm += std::pow (b.L[(size_t) k] + b.R[(size_t) k], 2); }
        std::printf ("       Warm Octave Side/Mid %.2f\n", std::sqrt (sd / sm));
        check (sd > 0.02 * sm, "Warm Octave weit im Stereofeld");
        // Timing: Einsatz der Oktave vs. Einsatz der (verzögerten) Stimme
        const int on0 = (int) fsPost;
        auto burst = [=] (int i) { return i >= on0 ? 0.3 * std::sin (2 * kPi * 196 * i / fsPost) + 0.1 * std::sin (2 * kPi * 392 * i / fsPost) : 0.0; };
        PostChain c2; auto bb = runPost (fx (cfOctave, 1), burst, nP, nullptr, &c2);
        const int Lat = c2.latencySamples() - 48;    // ohne Limiter-Lookahead (1 ms)
        // Residuum = Ausgang minus verzögerte Originalstimme
        std::vector<float> res ((size_t) nP);
        for (int k = 0; k < nP; ++k) res[(size_t) k] = (float) (bb.L[(size_t) k] - (k - Lat - 48 >= 0 ? burst (k - Lat - 48) : 0.0));
        // Hüllkurve der Oktave: erreicht sie 50 % ihres späteren Pegels kurz nach dem Stimmeinsatz?
        const double ref = rmsDb (res, (size_t) (on0 + 0.5 * fsPost), (size_t) (on0 + 0.9 * fsPost));
        int hit = -1; for (int k = on0; k < nP - 480; k += 48) if (rmsDb (res, (size_t) k, (size_t) (k + 480)) > ref - 6.0) { hit = k; break; }
        const double lagMs = 1000.0 * (hit - (on0 + Lat + 48)) / fsPost;
        std::printf ("       Warm Octave Einsatz relativ zur Stimme: %.1f ms\n", lagMs);
        check (hit > 0 && std::abs (lagMs) < 25.0, "Warm Octave liegt zeitlich auf der Originalspur");
    }
    {
        auto sig = [] (int i) { return 0.3 * std::sin (2 * kPi * 196 * i / fsPost) + 0.1 * std::sin (2 * kPi * 588 * i / fsPost); };
        auto b = runPost (fx (cfChoir, 1), sig, nP); auto r = runPost (fx (cfChoir, 0), sig, nP);
        const double up = layerAt (b, 392), ref = layerAt (r, 392), up2 = layerAt (b, 784);
        std::printf ("       Kinderchor: 392 Hz %.1f dB über Original, Ausreißer bei 784 Hz %.1f dB unter 392 Hz\n", gainToDb (up / (ref + 1e-9)), gainToDb (up / (up2 + 1e-9)));
        check (finite (b) && up > ref * 10.0, "Kinderchor singt eine Oktave höher");
    }
    {   // Monster Gang: links -3, rechts -6 Halbtöne
        auto b = runPost (fx (cfMonster, 1), [] (int i) { return 0.3 * std::sin (2 * kPi * 220 * i / fsPost); }, nP);
        const size_t a0 = (size_t) (1.5 * fsPost);
        const double l3 = dft (b.L, a0, 16384, 220 * std::pow (2.0, -3 / 12.0), fsPost), r6 = dft (b.R, a0, 16384, 220 * std::pow (2.0, -6 / 12.0), fsPost);
        const double l6 = dft (b.L, a0, 16384, 220 * std::pow (2.0, -6 / 12.0), fsPost), r3 = dft (b.R, a0, 16384, 220 * std::pow (2.0, -3 / 12.0), fsPost);
        std::printf ("       Monster Gang: L -3 HT %.1f dB, R -6 HT %.1f dB (Trennung)\n", gainToDb (l3 / (l6 + 1e-9)), gainToDb (r6 / (r3 + 1e-9)));
        check (finite (b) && l3 > l6 * 3 && r6 > r3 * 3, "Monster Gang: links -3, rechts -6 Halbtöne");
    }
    for (int i : { (int) cfDouble, (int) cfStadium, (int) cfVinyl })
    {
        auto b = runPost (fx (i, 1), voice (180, fsPost), nP);
        auto r = runPost (fx (i, 0), voice (180, fsPost), nP);
        double diff = 0; for (int k = nP / 2; k < nP; ++k) diff += std::abs (b.L[(size_t) k] - r.L[(size_t) k]);
        char msg[96]; std::snprintf (msg, sizeof msg, "Creative %d stabil und hörbar", i);
        check (finite (b) && diff > 1.0 && peakOf (b.L) < 4.0, msg);
    }
    {   // Kinderchor-Oktavgrenze: hohe Hauptstimme (880 Hz) -> Chor singt Unisono statt +12
        ChainParams p = fx (cfChoir, 1); p.creative.choirLimitHz = 440.0; p.creative.solo[cfChoir] = true;
        auto b = runPost (p, [] (int i) { return 0.3 * std::sin (2 * kPi * 880 * i / fsPost); }, nP);
        const size_t a0 = (size_t) (1.5 * fsPost);
        ChainParams q = p; q.creative.choirLimitHz = 1500.0;
        auto c2 = runPost (q, [] (int i) { return 0.3 * std::sin (2 * kPi * 880 * i / fsPost); }, nP);
        const double up = dft (b.L, a0, 16384, 1760, fsPost) + dft (b.R, a0, 16384, 1760, fsPost);
        const double upRef = dft (c2.L, a0, 16384, 1760, fsPost) + dft (c2.R, a0, 16384, 1760, fsPost);
        const double u = dft (b.L, a0, 16384, 880, fsPost) + dft (b.R, a0, 16384, 880, fsPost);
        const double uRef = dft (c2.L, a0, 16384, 880, fsPost) + dft (c2.R, a0, 16384, 880, fsPost);
        std::printf ("       Kinderchor über der Grenze: +12 %.1f dB, Unisono %+.1f dB gegenüber unterhalb\n", gainToDb (up / (upRef + 1e-9)), gainToDb (u / (uRef + 1e-9)));
        check (finite (b) && u > uRef * 10.0 && u > up * 5.0, "Kinderchor wechselt über der Grenze eine Oktave nach unten");
    }
    {   // Warm Octave Mono vs. Wide
        ChainParams pm = fx (cfOctave, 1); pm.creative.octaveWide = false;
        auto bm = runPost (pm, voice (220, fsPost), nP);
        ChainParams pw2 = fx (cfOctave, 1); pw2.creative.octaveWide = true;
        auto bw = runPost (pw2, voice (220, fsPost), nP);
        auto width = [&] (const Buf& b) { double sd = 0, sm = 0; for (int k = nP / 2; k < nP; ++k) { sd += std::pow (b.L[(size_t) k] - b.R[(size_t) k], 2); sm += std::pow (b.L[(size_t) k] + b.R[(size_t) k], 2); } return std::sqrt (sd / sm); };
        std::printf ("       Warm Octave Breite: Mono %.2f, Wide %.2f\n", width (bm), width (bw));
        check (width (bw) > width (bm) * 2.0, "Warm Octave: Wide deutlich breiter als Mono");
    }
    {   // Pitchdown MAIN: 1 Takt @120 (2 s) bis -5 HT, danach automatisch zurück auf normal
        ChainParams p; p.limiter = false; p.creative.pitchOn = true; p.creative.pitchDub = false; p.creative.pitchTime = 4; p.creative.pitchDepth = 5; p.creative.bpm = 120;
        auto b = runPost (p, [] (int i) { return 0.3 * std::sin (2 * kPi * 440 * i / fsPost); }, nP);
        const size_t a0 = (size_t) (1.85 * fsPost), a1 = (size_t) (2.5 * fsPost);
        const double fT = 440 * std::pow (2.0, -4.7 / 12.0);
        const double target = dft (b.L, a0, 4096, fT, fsPost), orig = dft (b.L, a0, 4096, 440, fsPost);
        const double back = dft (b.L, a1, 16384, 440, fsPost), stillLow = dft (b.L, a1, 16384, fT, fsPost);
        std::printf ("       Pitchdown MAIN: am Ende %.1f dB unter Original, danach wieder normal (%.1f dB)\n", gainToDb (target / (orig + 1e-9)), gainToDb (back / (stillLow + 1e-9)));
        check (finite (b) && target > orig * 3.0, "Pitchdown MAIN zieht die Hauptstimme herunter");
        check (back > stillLow * 10.0, "Pitchdown schaltet nach Ablauf der Zeit automatisch zurück");
        ChainParams q = p; q.creative.pitchDub = true;
        auto d = runPost (q, [] (int i) { return 0.3 * std::sin (2 * kPi * 440 * i / fsPost); }, nP);
        const double o2 = dft (d.L, a0, 4096, 440, fsPost), t2 = dft (d.L, a0, 4096, fT, fsPost);
        check (o2 > 100.0 && t2 > o2 * 0.1, "Pitchdown DUB: Hauptstimme bleibt, Drift-Kopie kommt dazu");
    }
    {   // Reverse: Atmer (Rauschen) lösen nichts aus
        PostChain c; ChainParams p = fx (cfReverse, 1); p.creative.reverseDiv = 2; p.creative.bpm = 120;
        Noise nz (5);
        const int on = (int) fsPost;
        auto breath = [&] (int i) { return (i >= on && i < on + (int) (0.3 * fsPost)) ? 0.08 * nz.next() : 0.0; };
        std::vector<float> L ((size_t) nP), R ((size_t) nP);
        for (int i = 0; i < nP; ++i) L[(size_t) i] = R[(size_t) i] = (float) breath (i);
        c.prepare (fsPost); c.setParams (p); ChainMeters m;
        for (int i = 0; i < nP; i += 256) { float* ch[2] = { L.data() + i, R.data() + i }; c.process (ch, 2, std::min (256, nP - i), m); }
        const int lat = c.latencySamples();
        double pre = 0; for (int k = on + lat - (int) (0.4 * fsPost); k < on + lat - 10; ++k) pre += std::abs (L[(size_t) k]);
        std::printf ("       Reverse bei Atmer: Energie davor %.4f\n", pre);
        check (pre < 0.05, "Reverse Hall ignoriert Atmer");
    }
    {   // NICHT DRÜCKEN: Silben werden durch Rülpser ersetzt
        FILE* bf = std::fopen ("Assets/burps.bin", "rb");
        if (bf != nullptr)
        {
            std::vector<char> blob (4000000); const size_t bn = std::fread (blob.data(), 1, blob.size(), bf); std::fclose (bf);
            BurpBank bank; const bool ok = bank.parse (blob.data(), bn); bank.prepare (fsPost);
            check (ok && bank.entries.size() > 30, "Rülps-Bank geladen");
            auto syll = [] (int i) { const double t = i / fsPost; const double ph = std::fmod (t, 0.5);
                                     return ph < 0.3 ? 0.25 * std::sin (2 * kPi * 196 * t) * std::sin (kPi * ph / 0.3) : 0.0; };
            auto run = [&] (double amt, bool on)
            {
                BurpStage r; r.setBank (&bank); r.prepare (fsPost);
                const int n = (int) (6 * fsPost); std::vector<double> o ((size_t) n); int L = 0;
                for (int i = 0; i < n; ++i) { float l = (float) syll (i), rr = l; float* ch[2] = { &l, &rr }; r.process (ch, 2, 1, on, amt); o[(size_t) i] = l; L = r.latencySamples(); }
                double diff = 0, ref = 0;
                for (int i = (int) (2 * fsPost); i < n; ++i) { const double x = syll (i - L); diff += std::pow (o[(size_t) i] - x, 2); ref += x * x; }
                return std::sqrt (diff / ref);
            };
            const double d0 = run (0.3, false), d1 = run (1.0, true);
            std::printf ("       Rülpser: aus %.3f, 100%% %.2f Abweichung\n", d0, d1);
            check (d0 < 1e-6 && d1 > 0.5 && std::isfinite (d1), "NICHT DRÜCKEN ersetzt Silben (aus = unverändert)");
        }
    }
    {   // BREATH: Atmer leiser, Gesang unverändert
        const double fs = 96000; BreathControl b; b.prepare (fs); Noise nz (3);
        auto sig = [&] (int i) { const double t = i / fs;
            if (t < 1.0) { double v = 0; for (int h = 1; h <= 6; ++h) v += std::sin (2 * kPi * 200 * h * t) / h; return 0.3 * v; }
            if (t > 1.2 && t < 1.6) { static Biquad hp; static bool init = false; if (! init) { hp.highPass (96000, 1500); init = true; } return 0.02 * hp.process (nz.next(), 0); }
            return 0.0; };
        double inV = 0, outV = 0, inB = 0, outB = 0;
        for (int i = 0; i < (int) (1.7 * fs); ++i)
        {
            const double x = sig (i); double l = x, r = x; b.process (l, r, 2, -1.0);
            const double t = i / fs;
            if (t > 0.5 && t < 0.95) { inV += x * x; outV += l * l; }
            if (t > 1.35 && t < 1.55) { inB += x * x; outB += l * l; }
        }
        std::printf ("       Breath -100: Gesang %.1f dB, Atmer %.1f dB\n", 10 * std::log10 (outV / inV), 10 * std::log10 (outB / inB));
        check (std::abs (10 * std::log10 (outV / inV)) < 0.5 && 10 * std::log10 (outB / inB) < -12.0, "Breath macht Atmer leiser, Gesang bleibt");
    }
    {   // DE-POP: Plosiv-Wummer wird gedämpft, ohne Eingriff = Original
        const double fs = 96000; DePop d; d.prepare (fs);
        auto sig = [&] (int i) { const double t = i / fs; double v = 0.1 * std::sin (2 * kPi * 400 * t) + 0.05 * std::sin (2 * kPi * 2200 * t);
                                 if (t > 0.5 && t < 0.56) v += 0.6 * std::sin (2 * kPi * 70 * (t - 0.5)) * std::sin (kPi * (t - 0.5) / 0.06); return v; };
        double inP = 0, outP = 0, maxDiff0 = 0;
        DePop z; z.prepare (fs);
        for (int i = 0; i < (int) (0.8 * fs); ++i)
        {
            const double x = sig (i); double l = x, r = x; d.process (l, r, 2, 1.0);
            double l0 = x, r0 = x; z.process (l0, r0, 2, 0.0);
            const double xd = i >= z.latencySamples() ? sig (i - z.latencySamples()) : 0.0;
            maxDiff0 = std::max (maxDiff0, std::abs (l0 - xd));
            const double t = (i - d.latencySamples()) / fs;
            if (t > 0.5 && t < 0.56) { inP += xd * xd; outP += l * l; }
        }
        std::printf ("       De-Pop: Plosiv %.1f dB, aus = Abweichung %.6f\n", 10 * std::log10 (outP / inP), maxDiff0);
        check (10 * std::log10 (outP / inP) < -3.0 && maxDiff0 < 1e-6, "De-Pop dämpft Plosive (aus = Original)");
    }
    {   // Solo: Originalstimme stumm
        ChainParams p = fx (cfMonster, 1); p.creative.solo[cfMonster] = true;
        auto b = runPost (p, [] (int i) { return 0.3 * std::sin (2 * kPi * 220 * i / fsPost); }, nP);
        const size_t a0 = (size_t) (1.5 * fsPost);
        const double orig = dft (b.L, a0, 16384, 220, fsPost) + dft (b.R, a0, 16384, 220, fsPost);
        const double eff = dft (b.L, a0, 16384, 220 * std::pow (2.0, -3 / 12.0), fsPost);
        std::printf ("       Solo: Effekt %.1f dB über Original\n", gainToDb (eff / (orig + 1e-9)));
        check (eff > orig * 10.0, "Solo schaltet die Originalstimme stumm");
    }
    {   // Rhythmic Gate 100 %: nur noch gegatetes Signal (Pausen fast stumm)
        ChainParams p = fx (cfGate, 1); p.creative.gateDiv = 1; p.creative.bpm = 120;
        auto b = runPost (p, [] (int i) { return 0.3 * std::sin (2 * kPi * 220 * i / fsPost); }, nP);
        double mx = -200, mn = 200; const int step = (int) (fsPost * 0.25 / 2 / 4);
        for (int k = nP / 2; k < nP - step; k += step) { const double e = rmsDb (b.L, (size_t) k, (size_t) (k + step)); mx = std::max (mx, e); mn = std::min (mn, e); }
        std::printf ("       Rhythmic Gate: offen %.1f dB, zu %.1f dB\n", mx, mn);
        check (finite (b) && mx - mn > 30.0, "Rhythmic Gate 100 %: durchgehende Stimme weg, nur gegatet");
    }
    {   // Glide Reverb: der Ausklang gleitet nach unten
        auto sig = [] (int i) { return (i >= (int) (0.5 * fsPost) && i < (int) (1.5 * fsPost)) ? 0.3 * std::sin (2 * kPi * 440 * i / fsPost) : 0.0; };
        ChainParams p = fx (cfGlide, 1); p.creative.glideLen = 4.0; p.creative.glideDepth = 12; p.creative.glideStart = 0.0; p.creative.glideTempo = 1.0;
        auto b = runPost (p, sig, (int) (5 * fsPost));
        const size_t a0 = (size_t) (3.0 * fsPost);
        const double orig = dft (b.L, a0, 16384, 440, fsPost) + dft (b.R, a0, 16384, 440, fsPost);
        double low = 0; for (double st = -9; st <= -3; st += 0.5) low += dft (b.L, a0, 16384, 440 * std::pow (2.0, st / 12.0), fsPost) + dft (b.R, a0, 16384, 440 * std::pow (2.0, st / 12.0), fsPost);
        const double tail = rmsDb (b.L, a0, a0 + 16384);
        std::printf ("       Glide Reverb: Ausklang %.1f dB, tiefer Anteil %.1f dB über Originalton\n", tail, gainToDb (low / (orig + 1e-9)));
        check (finite (b) && tail > -60.0 && low > orig * 2.0, "Glide Reverb gleitet im Ausklang nach unten");
        // Pegel im Vergleich zur Stimme (bei 100 %)
        const double sung = rmsDb (b.L, (size_t) (0.9 * fsPost), (size_t) (1.4 * fsPost));
        ChainParams ps = p; ps.creative.solo[cfGlide] = true;
        auto bs = runPost (ps, sig, (int) (5 * fsPost));
        std::printf ("       Glide Reverb solo: beim Singen %.1f dB, 0,5 s nach Ende %.1f dB (Stimme -13.5 dB, gesamt %.1f)\n",
                     rmsDb (bs.L, (size_t) (1.0 * fsPost), (size_t) (1.5 * fsPost)), rmsDb (bs.L, (size_t) (1.9 * fsPost), (size_t) (2.1 * fsPost)), sung);
    }
    {   // Reverse PRE (1 Takt): Teaser vor der Phrase
        const int onset = (int) (1.0 * fsPost);
        auto sig = [=] (int i) { return (i >= onset && i < onset + (int) (0.6 * fsPost)) ? 0.4 * std::sin (2 * kPi * 330 * i / fsPost) : 0.0; };
        ChainParams p = fx (cfReverse, 1); p.creative.reverseDiv = 0; p.creative.bpm = 120;
        PostChain c; auto b = runPost (p, sig, (int) (fsPost * 6), nullptr, &c);
        const int L = c.latencySamples();
        const int wordOut = onset + L;
        const double before = rmsDb (b.L, (size_t) (wordOut - 0.4 * fsPost), (size_t) (wordOut - 0.02 * fsPost));
        const double early  = rmsDb (b.L, (size_t) (wordOut - 2.5 * fsPost), (size_t) (wordOut - 2.2 * fsPost));
        std::printf ("       Reverse PRE 1 Takt: Latenz %.2f s, Teaser vor Wort %.1f dB (Anfang %.1f dB)\n", (double) L / fsPost, before, early);
        check (L > (int) (2.0 * fsPost) && before > -40.0 && before > early, "Reverse PRE kündigt die Phrase an");
        // nahtlos: die letzten 30 ms vor dem Wort dürfen nicht leise sein
        const double gap = rmsDb (b.L, (size_t) (wordOut - 0.03 * fsPost), (size_t) (wordOut - 0.002 * fsPost));
        std::printf ("       Reverse PRE direkt vor dem Wort (30 ms): %.1f dB\n", gap);
        check (gap > before - 10.0, "Reverse PRE geht ohne Pause ins Wort über");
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
