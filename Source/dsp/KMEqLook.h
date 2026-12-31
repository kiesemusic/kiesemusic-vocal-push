#pragma once
// KieseMusic Vocal Mix Designer – MANUAL EQ, Teile mit Vorschau:
//   SPEKTRAL-Bänder: innerhalb des Bandes wird jede Frequenz einzeln gezähmt, sobald sie über ihre Umgebung
//                    hinausragt (Kurzzeit-Spektrum, ~21 ms Vorschau = Latenz).
//   RESONANZEN:      FEST       – gelernte feste Kerben (vom Nachrichten-Thread gelernt, als Parameter gespeichert)
//                    DYNAMISCH  – dieselben Kerben, schneiden nur, wenn es dort gerade heraussticht
//                    FOLGEN     – schmale Kerben auf genau dem Oberton, der gerade heraussticht; wandern mit der Melodie
// Echtzeit: alles wird in prepare() angelegt, im Audio-Thread keine Speicheranforderungen.
#include "KMDsp.h"
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>
#include <algorithm>

namespace km
{
namespace eq
{
// ---------------------------------------------------------------- FFT (Radix 2, komplex, vorbereitete Tabellen)
class Fft
{
public:
    void prepare (int n)
    {
        N = n; rev.assign ((size_t) n, 0); tw.assign ((size_t) n / 2, {});
        int bits = 0; while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t) i] = r; }
        for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.0, -2.0 * kPi * i / n);
    }
    void run (std::complex<double>* a, bool inverse) const
    {
        for (int i = 0; i < N; ++i) if (i < rev[(size_t) i]) std::swap (a[i], a[rev[(size_t) i]]);
        for (int len = 2; len <= N; len <<= 1)
        {
            const int step = N / len, h = len / 2;
            for (int i = 0; i < N; i += len)
                for (int j = 0; j < h; ++j)
                {
                    std::complex<double> w = tw[(size_t) (j * step)]; if (inverse) w = std::conj (w);
                    const auto u = a[i + j], v = a[i + j + h] * w; a[i + j] = u + v; a[i + j + h] = u - v;
                }
        }
        if (inverse) for (int i = 0; i < N; ++i) a[i] /= (double) N;
    }
    int size() const { return N; }
private:
    int N = 0; std::vector<int> rev; std::vector<std::complex<double>> tw;
};

// ---------------------------------------------------------------- Tonhöhe (YIN) auf einem Ausschnitt
// x: W + tmax Werte; liefert Hz (0 = stimmlos) und Sicherheit 0..1. scratch: mindestens tmax + 2
inline double yinDetect (const float* x, int W, int tmin, int tmax, double sr, double* scratch, double& conf)
{
    conf = 0.0;
    double e = 0; for (int i = 0; i < W; ++i) e += (double) x[i] * x[i];
    if (std::sqrt (e / W) < 0.003) return 0.0;
    double run = 0; scratch[0] = 1.0;
    for (int t = 1; t <= tmax; ++t)
    {
        double s = 0; for (int j = 0; j < W; ++j) { const double d = (double) x[j] - x[j + t]; s += d * d; }
        run += s; scratch[t] = run > 0 ? s * t / run : 1.0;
    }
    int best = -1;
    for (int t = std::max (2, tmin); t < tmax; ++t) if (scratch[t] < 0.15) { while (t + 1 < tmax && scratch[t + 1] < scratch[t]) ++t; best = t; break; }
    if (best < 1) return 0.0;
    const double y0 = scratch[best - 1], y1 = scratch[best], y2 = scratch[best + 1], den = y0 - 2 * y1 + y2;
    const double sh = std::abs (den) > 1e-12 ? std::clamp (0.5 * (y0 - y2) / den, -0.5, 0.5) : 0.0;
    conf = 1.0 - y1;
    return sr / (best + sh);
}

// Gewicht eines Bandes bei Frequenz f (für SPEKTRAL): 1 in der Bandmitte, 0 weit weg
inline double spectralWeight (int type, double fc, double q, double f)
{
    switch (type)
    {
        case 0: case 5:  // Glocke, Kerbe
        {
            const double bw = std::max (0.08, 2.0 * std::asinh (1.0 / (2.0 * std::max (0.1, q))) / std::log (2.0));
            const double d = std::log2 (f / fc) / (0.5 * bw);
            return std::exp (-0.5 * d * d);
        }
        case 1: { const double r = std::pow (f / fc, 4.0); return 1.0 / (1.0 + r); }          // tiefer Kuhschwanz
        case 2: { const double r = std::pow (f / fc, 4.0); return r / (1.0 + r); }            // hoher Kuhschwanz
        default: return 0.0;
    }
}

//==============================================================================
class LookStage
{
public:
    static constexpr int kSpecBands = 8, kFixed = 6, kFollow = 3, kKmax = 40, kProf = 60;
    struct SpecBand { bool on = false; int type = 0; double freq = 1000, q = 1, thrDb = -30, rangeDb = -6; };
    struct Fixed { bool on = false; double freq = 1000, depthDb = 0, q = 10; };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        D = std::max (1, (int) std::lround (fs / 48000.0)); dfs = fs / D;
        N = 1; while (N < 1024 * D) N <<= 1; hop = N / 4;
        fft.prepare (N);
        win.assign ((size_t) N, 0.0); for (int i = 0; i < N; ++i) win[(size_t) i] = std::sqrt (0.5 - 0.5 * std::cos (2.0 * kPi * i / N));   // Wurzel-Hann (Analyse + Synthese)
        winSum = 0; for (double w : win) winSum += w;
        for (int c = 0; c < 2; ++c) { inBuf[(size_t) c].assign ((size_t) N, 0.0); outAcc[(size_t) c].assign ((size_t) N, 0.0); spec[(size_t) c].assign ((size_t) N, {}); }
        binDb.assign ((size_t) N / 2 + 1, -120.0); envDb = binDb; prefix.assign ((size_t) N / 2 + 2, 0.0);
        gTgt.assign ((size_t) N / 2 + 1, 0.0); gCur = gTgt; gLin.assign ((size_t) N / 2 + 1, 1.0);
        envLo.assign ((size_t) N / 2 + 1, 0); envHi = envLo;
        const double binHz = fs / N;
        for (int k = 0; k <= N / 2; ++k)
        {
            const double f = std::max (binHz, k * binHz);
            envLo[(size_t) k] = std::clamp ((int) (f / 1.122 / binHz), 0, N / 2);
            envHi[(size_t) k] = std::clamp ((int) (f * 1.122 / binHz) + 1, 0, N / 2);
        }
        relC = std::exp (-(double) hop / (0.08 * fs));
        // Anzeige: Absenkung auf kCurve Punkte (20 Hz .. 20 kHz, logarithmisch), je Punkt die stärkste Absenkung seiner Bins
        for (int pt = 0; pt < kCurve; ++pt)
        {
            const double fa = 20.0 * std::pow (1000.0, (double) pt / kCurve), fb = 20.0 * std::pow (1000.0, (double) (pt + 1) / kCurve);
            ptLo[(size_t) pt] = std::clamp ((int) std::ceil (fa / binHz), 1, N / 2); ptHi[(size_t) pt] = std::clamp ((int) std::floor (fb / binHz), 0, N / 2);
            ptFr[(size_t) pt] = std::clamp (std::sqrt (fa * fb) / binHz, 1.0, (double) N / 2 - 1);
        }
        for (auto& c : liveCurve) c.store (0.0f);
        // Resonanzen FOLGEN: Analyse auf ~48 kHz
        NF = 2048; fHop = 128;
        dRing.assign (4096, 0.0f); dW = 0; accN = 0; acc = 0;
        frame.assign ((size_t) NF, {}); fwin.assign ((size_t) NF, 0.0); for (int i = 0; i < NF; ++i) fwin[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * kPi * i / (NF - 1));
        P.assign ((size_t) NF / 2, 0.0);
        ffft.prepare (NF);
        D2 = std::max (1, (int) std::lround (dfs / 12000.0)); yfs = dfs / D2;
        yRing.assign (2048, 0.0f); yW = 0; yAcc = 0; yCnt = 0; yTmp.assign (1024, 0.0f); yScratch.assign (512, 0.0);
        yLp1.lowPass (dfs, std::min (2500.0, 0.2 * dfs)); yLp2.lowPass (dfs, std::min (2500.0, 0.2 * dfs));
        exA = std::exp (-(double) fHop / (0.02 * dfs)); exR = std::exp (-(double) fHop / (0.08 * dfs)); profC = std::exp (-(double) fHop / (8.0 * dfs));
        sAtk = std::exp (-1.0 / (0.012 * fs)); sRel = std::exp (-1.0 / (0.06 * fs)); fGl = std::exp (-1.0 / (0.002 * fs));
        dEnv = std::exp (-1.0 / (0.01 * fs)); dTyp = std::exp (-1.0 / (3.0 * fs)); dAtk = std::exp (-1.0 / (0.004 * fs)); dRel = std::exp (-1.0 / (0.06 * fs));
        // Verzögerung, wenn nur FOLGEN läuft (ohne Spektral-Bänder)
        for (auto& d : dly) d.assign ((size_t) N, 0.0);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { std::fill (inBuf[(size_t) c].begin(), inBuf[(size_t) c].end(), 0.0); std::fill (outAcc[(size_t) c].begin(), outAcc[(size_t) c].end(), 0.0); std::fill (dly[(size_t) c].begin(), dly[(size_t) c].end(), 0.0); }
        std::fill (gCur.begin(), gCur.end(), 0.0); std::fill (gLin.begin(), gLin.end(), 1.0);
        inPos = 0; outPos = 0; hopCnt = 0; dlyPos = 0;
        ex.fill (0.0); prof.fill (-200.0); pvar.fill (25.0); f0Last = 0;
        for (auto& s : slots) { s = Slot(); }
        for (auto& f : fixedSt) f = FixedState();
        fHopCnt = 0;
    }

    // ---- Einstellungen (Audio-Thread, je Block)
    void setSpectral (int i, const SpecBand& b) { spBands[(size_t) i] = b; }
    void setReso (bool on, int mode, double strength) { resoOn = on; resoMode = mode; amt = std::clamp (strength, 0.0, 3.0); }
    void setFixed (int i, const Fixed& f) { fixed[(size_t) i] = f; }

    bool anySpectral() const { for (auto& b : spBands) if (b.on) return true; return false; }
    bool needLook() const { return anySpectral() || (resoOn && resoMode == 2); }
    int latencyIfNeeded() const { return N; }      // Vorschau in Samples, wenn needLook()

    // ---- ein Stereo-Sample, in place. look = needLook() (einmal je Block bestimmen)
    inline void process (double& l, double& r, int numCh, bool look)
    {
        if (look)
        {
            const bool spOn = anySpectral();
            if (resoOn && resoMode == 2) analyseIn (0.5 * (l + (numCh > 1 ? r : l)));
            if (spOn) { stft (l, r, numCh); curveZero = false; }
            else
            {
                if (! curveZero) { for (auto& c : liveCurve) c.store (0.0f); curveZero = true; }   // nur Verzögerung (Vorschau für FOLGEN)
                const double a = dly[0][(size_t) dlyPos], b = dly[1][(size_t) dlyPos];
                dly[0][(size_t) dlyPos] = l; dly[1][(size_t) dlyPos] = r; dlyPos = (dlyPos + 1) % N; l = a; r = b;
            }
            if (resoOn && resoMode == 2) follow (l, r, numCh);
        }
        if (resoOn && (resoMode == 0 || resoMode == 1)) fixedNotches (l, r, numCh);
    }

    // ---- Anzeige (Nachrichten-Thread liest)
    struct Live { std::atomic<float> f { 0 }, d { 0 }; };
    std::array<Live, kFollow> liveFollow;                    // FOLGEN: wo die Kerben gerade sitzen
    std::array<std::atomic<float>, kFixed> liveFixedDb {};    // FEST/DYNAMISCH: aktuelle Tiefe
    std::array<std::atomic<float>, kSpecBands> liveSpecDb {}; // SPEKTRAL: stärkste Absenkung im Band gerade
    static constexpr int kCurve = 1024;
    std::array<std::atomic<float>, kCurve> liveCurve {};      // SPEKTRAL: Absenkung über der Frequenz (20 Hz .. 20 kHz, log), für die Kurve
    float curveAt (double f) const                            // Nachrichten-Thread
    {
        const double x = std::clamp (std::log (f / 20.0) / std::log (1000.0) * kCurve - 0.5, 0.0, (double) kCurve - 1.001);
        const int i = (int) x; const double fr = x - i;
        return (float) (liveCurve[(size_t) i].load() * (1.0 - fr) + liveCurve[(size_t) i + 1].load() * fr);
    }

private:
    // ================================================================= SPEKTRAL
    void stft (double& l, double& r, int numCh)
    {
        inBuf[0][(size_t) inPos] = l; inBuf[1][(size_t) inPos] = numCh > 1 ? r : l;
        inPos = (inPos + 1) % N;
        l = outAcc[0][(size_t) outPos]; r = numCh > 1 ? outAcc[1][(size_t) outPos] : l;
        if (++outPos >= hop)
        {
            outPos = 0;
            // fertige Werte abgeben: um hop nach vorn schieben
            for (int c = 0; c < 2; ++c) { auto& o = outAcc[(size_t) c]; std::copy (o.begin() + hop, o.end(), o.begin()); std::fill (o.end() - hop, o.end(), 0.0); }
            frameSpectral (numCh);
        }
    }
    void frameSpectral (int numCh)
    {
        const int nc = numCh > 1 ? 2 : 1;
        for (int c = 0; c < nc; ++c)
        {
            auto& s = spec[(size_t) c]; const auto& in = inBuf[(size_t) c];
            for (int i = 0; i < N; ++i) s[(size_t) i] = in[(size_t) ((inPos + i) % N)] * win[(size_t) i];
            fft.run (s.data(), false);
        }
        const int K = N / 2;
        const double norm = 2.0 / winSum;
        for (int k = 0; k <= K; ++k)
        {
            double p = std::norm (spec[0][(size_t) k]); if (nc > 1) p = 0.5 * (p + std::norm (spec[1][(size_t) k]));
            binDb[(size_t) k] = 10.0 * std::log10 (p * norm * norm + 1e-20);
        }
        prefix[0] = 0; for (int k = 0; k <= K; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + binDb[(size_t) k];
        for (int k = 0; k <= K; ++k) { const int a = envLo[(size_t) k], b = envHi[(size_t) k]; envDb[(size_t) k] = (prefix[(size_t) b + 1] - prefix[(size_t) a]) / (b - a + 1); }
        std::fill (gTgt.begin(), gTgt.end(), 0.0);
        const double binHz = fs / N;
        std::array<double, kSpecBands> mx {}; mx.fill (0.0);
        for (int b = 0; b < kSpecBands; ++b)
        {
            const auto& sb = spBands[(size_t) b]; if (! sb.on) continue;
            const double rng = -std::abs (sb.rangeDb);
            if (rng > -0.05) continue;
            for (int k = 1; k < K; ++k)
            {
                const double w = spectralWeight (sb.type, sb.freq, sb.q, k * binHz); if (w < 0.02) continue;
                const double over = binDb[(size_t) k] - std::max (sb.thrDb, envDb[(size_t) k] + 2.0);
                if (over > 0.0) { const double g = std::max (rng, -over) * w; gTgt[(size_t) k] += g; }
            }
        }
        for (int k = 0; k <= K; ++k)
        {
            const double t = std::max (-24.0, gTgt[(size_t) k]); double& g = gCur[(size_t) k];
            g = t < g ? g + 0.6 * (t - g) : t + relC * (g - t);
            gLin[(size_t) k] = std::pow (10.0, g / 20.0);
        }
        for (int pt = 0; pt < kCurve; ++pt)
        {
            double v;
            if (ptHi[(size_t) pt] >= ptLo[(size_t) pt]) { v = 0.0; for (int k = ptLo[(size_t) pt]; k <= ptHi[(size_t) pt]; ++k) v = std::min (v, gCur[(size_t) k]); }
            else { const double x = ptFr[(size_t) pt]; const int k = (int) x; const double fr = x - k; v = gCur[(size_t) k] + fr * (gCur[(size_t) k + 1] - gCur[(size_t) k]); }
            liveCurve[(size_t) pt].store ((float) v);
        }
        for (int b = 0; b < kSpecBands; ++b)
        {
            const auto& sb = spBands[(size_t) b]; if (! sb.on) { liveSpecDb[(size_t) b].store (0.0f); continue; }
            double m = 0; const int k0 = std::max (1, (int) (sb.freq / 1.5 / binHz)), k1 = std::min (K - 1, (int) (sb.freq * 1.5 / binHz) + 1);
            for (int k = k0; k <= k1; ++k) m = std::min (m, gCur[(size_t) k] * std::min (1.0, spectralWeight (sb.type, sb.freq, sb.q, k * binHz) * 1.5));
            mx[(size_t) b] = m; liveSpecDb[(size_t) b].store ((float) m);
        }
        for (int c = 0; c < nc; ++c)
        {
            auto& s = spec[(size_t) c];
            for (int k = 0; k <= K; ++k) { s[(size_t) k] *= gLin[(size_t) k]; if (k > 0 && k < K) s[(size_t) (N - k)] = std::conj (s[(size_t) k]); }
            fft.run (s.data(), true);
            auto& o = outAcc[(size_t) c];
            for (int i = 0; i < N; ++i) o[(size_t) i] += s[(size_t) i].real() * win[(size_t) i] * 0.5;    // Wurzel-Hann² bei 1/4 Schritt: Summe 2
        }
        if (nc == 1) outAcc[1] = outAcc[0];
    }

    // ================================================================= RESONANZEN: FOLGEN
    void analyseIn (double mono)
    {
        acc += mono;
        if (++accN < D) return;
        const float v = (float) (acc / D); acc = 0; accN = 0;
        dRing[(size_t) dW] = v; dW = (dW + 1) & 4095;
        // für die Tonhöhe: Tiefpass und auf ~12 kHz
        const double y = yLp2.process (yLp1.process (v, 0), 0);
        yAcc += y; if (++yCnt >= D2) { yRing[(size_t) yW] = (float) (yAcc / D2); yW = (yW + 1) & 2047; yAcc = 0; yCnt = 0; }
        if (++fHopCnt >= fHop) { fHopCnt = 0; followHop(); }
    }
    void followHop()
    {
        // Fenstermitte = jetzt − NF/2: genau der Moment, der gerade (verzögert) ausgegeben wird
        const int W = (int) (0.04 * yfs);
        const int tmax = std::min ((int) (yfs / 70.0), 400), tmin = std::max (2, (int) (yfs / 1100.0));
        // YIN-Ausschnitt endet so spät wie möglich (wenig vor jetzt), Mitte nahe am Ausgabemoment
        const int need = W + tmax;
        const int end = yW, start = end - need;
        for (int i = 0; i < need; ++i) yTmp[(size_t) i] = yRing[(size_t) ((start + i) & 2047)];
        double conf = 0; const double f0 = yinDetect (yTmp.data(), W, tmin, tmax, yfs, yScratch.data(), conf);
        std::array<double, kKmax + 1> exNow {}; exNow.fill (0.0);
        std::array<double, kKmax + 1> fk {}; fk.fill (0.0);
        std::array<double, kKmax + 1> share {}; share.fill (0.0);      // Anteil des Obertons an der Gesamtenergie
        const double T = std::max (0.5, 7.0 - 5.0 * amt), ratio = 0.45 + 1.4 * amt, maxCut = std::min (30.0, 4.0 + 10.0 * amt);
        const double capOne = 0.12 + 0.48 * amt, capAll = 0.10 + 0.40 * amt;   // Energie-Grenzen (einzeln / zusammen), wachsen mit der Stärke
        if (f0 > 60.0 && conf > 0.85)
        {
            for (int i = 0; i < NF; ++i) frame[(size_t) i] = dRing[(size_t) ((dW - NF + i) & 4095)] * fwin[(size_t) i];
            ffft.run (frame.data(), false);
            const double binHz = dfs / NF; double tot = 0;
            for (int i = 0; i < NF / 2; ++i) { P[(size_t) i] = std::norm (frame[(size_t) i]); tot += P[(size_t) i]; }
            const double totDb = 10.0 * std::log10 (tot + 1e-20);
            std::array<double, kKmax + 2> Hd {}; Hd.fill (-200.0);
            auto dbp = [] (double p) { return 10.0 * std::log10 (p + 1e-20); };
            for (int k = 1; k <= kKmax && k * f0 < 13000.0 && k * f0 < 0.45 * dfs; ++k)
            {
                const double fc = k * f0;
                const int lo = std::max (1, (int) ((fc - 0.3 * f0) / binHz)), hi = std::min (NF / 2 - 2, (int) ((fc + 0.3 * f0) / binHz) + 1);
                int m = lo; for (int i = lo; i <= hi; ++i) if (P[(size_t) i] > P[(size_t) m]) m = i;
                m = std::clamp (m, 1, NF / 2 - 2);
                const double a = dbp (P[(size_t) m - 1]), b = dbp (P[(size_t) m]), c = dbp (P[(size_t) m + 1]), den = a - 2 * b + c;
                const double sh = std::abs (den) > 1e-9 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
                Hd[(size_t) k] = b - 0.25 * (a - c) * sh; fk[(size_t) k] = (m + sh) * binHz;
                { double e = 0; for (int i = lo; i <= hi; ++i) e += P[(size_t) i]; share[(size_t) k] = tot > 0 ? e / tot : 0.0; }
            }
            auto band = [] (double f) { return std::clamp ((int) std::floor (6.0 * std::log2 (std::max (100.0, f) / 100.0)), 0, kProf - 1); };
            for (int k = 2; k <= kKmax && fk[(size_t) k] > 0.0; ++k)
            {
                if (fk[(size_t) k] < 900.0 || fk[(size_t) k] > 5500.0) continue;              // darüber: Zischlaute (De-Esser)
                double nb[6]; int nn = 0;
                for (int j = k - 3; j <= k + 3; ++j) if (j != k && j >= 1 && j <= kKmax && Hd[(size_t) j] > -150.0) nb[nn++] = Hd[(size_t) j];
                if (nn < 3) continue;
                std::nth_element (nb, nb + nn / 2, nb + nn);
                const double e = Hd[(size_t) k] - nb[nn / 2];
                double valley = 1e30;
                { const int va = std::max (1, (int) ((fk[(size_t) k] - 0.5 * f0) / binHz)), vb = std::min (NF / 2 - 1, (int) ((fk[(size_t) k] + 0.5 * f0) / binHz));
                  for (int i = va; i <= vb; ++i) if (std::abs (i * binHz - fk[(size_t) k]) > 0.3 * f0) valley = std::min (valley, P[(size_t) i]); }
                const bool tonal = Hd[(size_t) k] - dbp (valley) > 12.0;
                const int bi = band (fk[(size_t) k]); const double rel = Hd[(size_t) k] - totDb;
                const double over = prof[(size_t) bi] < -150.0 ? 0.0 : rel - prof[(size_t) bi] - 1.6 * std::sqrt (pvar[(size_t) bi]);
                if (tonal && Hd[(size_t) k] > totDb - 32.0 && e > 2.0) exNow[(size_t) k] = std::max (0.0, std::min (over, e + 3.0));
            }
            for (int k = 2; k <= kKmax && fk[(size_t) k] > 0.0; ++k)
                if (fk[(size_t) k] >= 400.0)
                {
                    const int bi = band (fk[(size_t) k]); const double rel = Hd[(size_t) k] - totDb;
                    if (prof[(size_t) bi] < -150.0) prof[(size_t) bi] = rel;
                    else { const double d = rel - prof[(size_t) bi]; prof[(size_t) bi] += (1.0 - profC) * d; pvar[(size_t) bi] = profC * pvar[(size_t) bi] + (1.0 - profC) * d * d; }
                }
        }
        for (int k = 0; k <= kKmax; ++k) ex[(size_t) k] = exNow[(size_t) k] > ex[(size_t) k] ? exA * ex[(size_t) k] + (1 - exA) * exNow[(size_t) k] : exR * ex[(size_t) k] + (1 - exR) * exNow[(size_t) k];
        int want[kFollow]; int nw = 0;
        {
            int cand[kKmax + 1]; int nc = 0; for (int k = 2; k <= kKmax; ++k) if (ex[(size_t) k] > T && fk[(size_t) k] > 0.0) cand[nc++] = k;
            std::sort (cand, cand + nc, [&] (int a, int b) { return ex[(size_t) a] > ex[(size_t) b]; });
            nw = std::min (nc, kFollow); for (int i = 0; i < nw; ++i) want[i] = cand[i];
        }
        // Fächer folgen einer FREQUENZ, nicht einer Obertonnummer: so springt eine tiefe Kerbe nie quer über das
        // Spektrum (z. B. wenn die Tonhöhe kurz eine Oktave falsch erkannt wird) und kein Oberton bekommt zwei Kerben
        const bool voiced = f0 > 60.0 && conf > 0.85;
        std::array<bool, kFollow> owned {}; owned.fill (false);
        for (int i = 0; i < nw; ++i)
        {
            const int k = want[i]; const double fw = fk[(size_t) k];
            int best = -1; double bd = 0.06;
            for (int j = 0; j < kFollow; ++j)
            {
                auto& sl = slots[(size_t) j];
                if (owned[(size_t) j] || sl.k <= 0 || (sl.dT >= 0.0 && std::abs (sl.d) < 0.3)) continue;
                const double d = std::abs (std::log (fw / std::max (20.0, sl.fT)));
                if (d < bd) { bd = d; best = j; }
            }
            if (best < 0)
                for (int j = 0; j < kFollow; ++j) { auto& sl = slots[(size_t) j]; if (! owned[(size_t) j] && sl.dT >= 0.0 && std::abs (sl.d) < 0.3) { best = j; sl.f = fw; break; } }
            if (best < 0) continue;
            auto& sl = slots[(size_t) best]; owned[(size_t) best] = true;
            sl.k = k; sl.fT = fw;
            double cut = std::min (maxCut, ratio * (ex[(size_t) k] - T + 1.5));
            // Trägt der Oberton viel von der Stimme (hohe Töne: oft der 2. Oberton), nur so tief schneiden,
            // dass höchstens ~25 % Energie fehlt – sonst klingt es wie ein Aussetzer
            const double F = share[(size_t) k];
            if (F > capOne) cut = std::min (cut, -10.0 * std::log10 (std::max (1.0e-3, 1.0 - capOne / F)));
            sl.dT = -cut;
            sl.q = std::clamp (sl.fT / (0.28 * std::max (80.0, f0)), 4.0, 40.0);
        }
        for (int j = 0; j < kFollow; ++j)
        {
            auto& sl = slots[(size_t) j]; if (owned[(size_t) j]) continue;
            sl.dT = 0.0;                                               // ausblenden, an Ort und Stelle
            if (voiced && sl.k > 0)
            {   // beim Ausblenden dem nächsten Oberton folgen, aber nur kleine Schritte
                const int kk = std::clamp ((int) std::lround (sl.fT / f0), 1, kKmax);
                if (fk[(size_t) kk] > 0.0 && std::abs (std::log (fk[(size_t) kk] / sl.fT)) < 0.06) { sl.fT = fk[(size_t) kk]; sl.k = kk; } else sl.k = -1;
            }
            else if (! voiced) sl.k = sl.k > 0 ? sl.k : -1;
        }
        // alle Kerben zusammen: höchstens ~20 % der Energie wegnehmen (nie wie ein Aussetzer klingen)
        {
            double rem = 0; for (auto& s : slots) if (s.k > 0 && s.k <= kKmax && s.dT < 0) rem += share[(size_t) s.k] * (1.0 - std::pow (10.0, s.dT / 10.0));   // nur Fächer mit Kerbe
            if (rem > capAll)
                for (auto& s : slots) if (s.k > 0 && s.k <= kKmax && s.dT < 0)
                {
                    const double F = share[(size_t) s.k]; if (F <= 0) continue;
                    const double want = F * (1.0 - std::pow (10.0, s.dT / 10.0)) * (capAll / rem);   // anteilig kürzen
                    s.dT = 10.0 * std::log10 (std::max (1.0e-3, 1.0 - want / F));
                }
        }
       #ifdef KM_FOLLOW_DEBUG
        { static long hopN = 0; ++hopN; std::fprintf (stderr, "%.3f f0 %.0f c %.2f |", hopN * fHop / dfs, f0, conf); for (auto& s : slots) std::fprintf (stderr, " k%d %.0fHz T%.1f d%.1f F%.2f", s.k, s.fT, s.dT, s.d, s.k > 0 && s.k <= kKmax ? share[(size_t) s.k] : 0.0); std::fprintf (stderr, "\n"); }
       #endif
        for (int i = 0; i < kFollow; ++i) { liveFollow[(size_t) i].f.store ((float) (slots[(size_t) i].k > 0 ? slots[(size_t) i].f : 0.0)); liveFollow[(size_t) i].d.store ((float) slots[(size_t) i].d); }
    }
    void follow (double& l, double& r, int numCh)
    {
        ++coefCnt;
        for (auto& s : slots)
        {
            s.d = s.dT < s.d ? sAtk * s.d + (1 - sAtk) * s.dT : sRel * s.d + (1 - sRel) * s.dT;
            s.f = fGl * s.f + (1 - fGl) * s.fT;
            if (s.d > -0.05) { s.bq.reset(); continue; }
            if ((coefCnt & 31) == 0 || ! s.ready) { s.bq.peak (fs, std::clamp (s.f, 40.0, 0.45 * fs), s.q, s.d); s.ready = true; }
            l = s.bq.process (l, 0); if (numCh > 1) r = s.bq.process (r, 1);
        }
        if (numCh < 2) r = l;
    }

    // ================================================================= RESONANZEN: FEST / DYNAMISCH
    void fixedNotches (double& l, double& r, int numCh)
    {
        const double scale = 0.35 + 0.95 * amt;                 // Stärke 70 % = gelernte Tiefe
        const double mono = 0.5 * (l + (numCh > 1 ? r : l));
        ++fixCnt;
        for (int i = 0; i < kFixed; ++i)
        {
            const auto& fx = fixed[(size_t) i]; auto& st = fixedSt[(size_t) i];
            if (! fx.on || fx.depthDb > -0.05) { st.d = 0; continue; }
            const double depth = std::max (-15.0, fx.depthDb * scale);
            double dNow = depth;
            if (resoMode == 1)
            {   // DYNAMISCH: Pegel in der Kerbe gegen die Umgebung, verglichen mit dem Üblichen
                if ((fixCnt & 255) == 1 || std::abs (st.fSet - fx.freq) > 0.5) { st.scN.bandPass (fs, fx.freq, fx.q); st.scW.bandPass (fs, fx.freq, 1.0); st.fSet = fx.freq; }
                const double a = st.scN.process (mono, 0), w = st.scW.process (mono, 0);
                st.lvN = dEnv * st.lvN + (1 - dEnv) * a * a; st.lvW = dEnv * st.lvW + (1 - dEnv) * w * w;
                const double rr = 10.0 * std::log10 (st.lvN + 1e-20) - 10.0 * std::log10 (st.lvW + 1e-20);
                if (st.lvW > 1.0e-7) st.typ = st.typ < -50.0 ? rr : dTyp * st.typ + (1 - dTyp) * rr;
                const double over = rr - st.typ - 1.0;
                dNow = st.lvW > 1.0e-7 ? -std::clamp (over * 1.2, 0.0, std::abs (depth) * 1.4) : 0.0;
                st.d = dNow < st.d ? dAtk * st.d + (1 - dAtk) * dNow : dRel * st.d + (1 - dRel) * dNow;
            }
            else st.d = depth;
            if ((fixCnt & 31) == 0 || std::abs (st.dSet - st.d) > 0.25 || std::abs (st.qfSet - fx.freq) > 0.5) { st.cut.peak (fs, std::clamp (fx.freq, 40.0, 0.45 * fs), fx.q, st.d); st.dSet = st.d; st.qfSet = fx.freq; }
            l = st.cut.process (l, 0); if (numCh > 1) r = st.cut.process (r, 1);
            if ((fixCnt & 511) == 0) liveFixedDb[(size_t) i].store ((float) st.d);
        }
        if (numCh < 2) r = l;
    }

    // RBJ-Glocke / Bandpass (eigene kleine Biquads mit zwei Kanälen)
    struct Bq2
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; double z1[2] { 0, 0 }, z2[2] { 0, 0 };
        void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
        void peak (double sr, double f, double q, double db)
        {
            const double A = std::pow (10.0, db / 40.0), w = 2 * kPi * f / sr, al = std::sin (w) / (2 * q), c = std::cos (w), a0 = 1 + al / A;
            b0 = (1 + al * A) / a0; b1 = -2 * c / a0; b2 = (1 - al * A) / a0; a1 = -2 * c / a0; a2 = (1 - al / A) / a0;
        }
        void bandPass (double sr, double f, double q)
        {
            const double w = 2 * kPi * std::clamp (f, 20.0, 0.45 * sr) / sr, al = std::sin (w) / (2 * q), c = std::cos (w), a0 = 1 + al;
            b0 = al / a0; b1 = 0; b2 = -al / a0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
        }
        void lowPass (double sr, double f)
        {
            const double w = 2 * kPi * f / sr, al = std::sin (w) / (2 * 0.7071), c = std::cos (w), a0 = 1 + al;
            b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
        }
        inline double process (double x, int ch) { const double y = b0 * x + z1[ch]; z1[ch] = b1 * x - a1 * y + z2[ch]; z2[ch] = b2 * x - a2 * y; return y; }
    };
    struct Slot { int k = -1; double f = 1000, fT = 1000, d = 0, dT = 0, q = 8; bool ready = false; Bq2 bq; };
    struct FixedState { Bq2 cut, scN, scW; double d = 0, dSet = 99, qfSet = -1, fSet = -1, lvN = 1e-9, lvW = 1e-9, typ = -100; };

    double fs = 48000, dfs = 48000, yfs = 12000; int D = 1, D2 = 4;
    // Spektral
    int N = 2048, hop = 512, inPos = 0, outPos = 0, hopCnt = 0; double winSum = 1, relC = 0.9;
    Fft fft; std::vector<double> win;
    std::array<std::vector<double>, 2> inBuf, outAcc, dly; int dlyPos = 0;
    std::array<std::vector<std::complex<double>>, 2> spec;
    std::vector<double> binDb, envDb, prefix, gTgt, gCur, gLin; std::vector<int> envLo, envHi;
    std::array<SpecBand, kSpecBands> spBands {};
    std::array<int, kCurve> ptLo {}, ptHi {}; std::array<double, kCurve> ptFr {}; bool curveZero = true;
    // Resonanzen
    bool resoOn = false; int resoMode = 2; double amt = 0.7;
    int NF = 2048, fHop = 128, fHopCnt = 0, dW = 0, accN = 0; double acc = 0;
    std::vector<float> dRing; std::vector<std::complex<double>> frame; std::vector<double> fwin, P; Fft ffft;
    std::vector<float> yRing, yTmp; std::vector<double> yScratch; int yW = 0, yCnt = 0; double yAcc = 0; Bq2 yLp1, yLp2;
    std::array<double, kKmax + 1> ex {}; std::array<double, kProf> prof {}, pvar {};
    double exA = 0, exR = 0, profC = 0, sAtk = 0, sRel = 0, fGl = 0, f0Last = 0;
    std::array<Slot, kFollow> slots {}; unsigned coefCnt = 0;
    std::array<Fixed, kFixed> fixed {}; std::array<FixedState, kFixed> fixedSt {}; unsigned fixCnt = 0;
    double dEnv = 0, dTyp = 0, dAtk = 0, dRel = 0;
};

} // namespace eq
} // namespace km
