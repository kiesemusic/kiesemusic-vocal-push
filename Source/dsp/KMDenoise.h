// KieseMusic Vocal Push – ENTRAUSCHER (v20.2)
//
// Nimmt durchgehende Hintergrundgeräusche (Brummen, Surren, Rauschen, Pfeiftöne) heraus, ohne Gate:
//  - Rauschprofil wird automatisch gesucht (Minimum-Statistik über 5 s, nur aus Momenten ohne Gesang,
//    damit die Schätzung bei langen Phrasen nicht mit der Stimme hochklettert), danach Mittelwert in den Pausen
//  - Wiener-Gewinn pro Frequenzlinie mit entscheidungsgerichteter SNR-Schätzung, Untergrenze je Stärke
//  - Atmer-Erkennung (über dem Rauschen, aber ohne Tonhöhe): dort breitbandig und sanft (höchstens 3–6 dB),
//    damit Atmer nicht "zwitschern"
//  - Glättung über Frequenz und Zeit gegen "Blubbern"
// STFT mit sqrt-Hann, 75 % Überlappung; feste Latenz = Fenstergröße - 1 (2047 bei 44,1/48 kHz).
// Beide Kanäle laufen in EINER komplexen FFT (links = Real-, rechts = Imaginärteil), weil derselbe reelle
// Gewinn auf beide Kanäle angewendet wird.
#pragma once
#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

namespace km
{

static constexpr double kPiD = 3.14159265358979323846;

class Denoiser
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        F = fs <= 50000.0 ? 2048 : (fs <= 100000.0 ? 4096 : 8192);
        H = F / 4; B = F / 2 + 1;
        win.assign ((size_t) F, 0.0f);
        for (int i = 0; i < F; ++i) win[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * kPiD * i / F));
        // FFT-Tabellen
        bitrev.assign ((size_t) F, 0);
        int lg = 0; while ((1 << lg) < F) ++lg;
        for (int i = 0; i < F; ++i) { int r = 0; for (int b = 0; b < lg; ++b) if (i & (1 << b)) r |= 1 << (lg - 1 - b); bitrev[(size_t) i] = r; }
        tw.resize ((size_t) F / 2);
        for (int i = 0; i < F / 2; ++i) tw[(size_t) i] = std::complex<float> ((float) std::cos (2.0 * kPiD * i / F), (float) -std::sin (2.0 * kPiD * i / F));
        Z.assign ((size_t) F, {}); A.assign ((size_t) F, {});
        inL.assign ((size_t) F, 0.0f); inR.assign ((size_t) F, 0.0f);
        accL.assign ((size_t) (2 * F), 0.0f); accR.assign ((size_t) (2 * F), 0.0f);
        dlyL.assign ((size_t) (2 * F), 0.0f); dlyR.assign ((size_t) (2 * F), 0.0f);
        subLen = std::max (1, (int) std::round (0.25 * fs / H));
        auto vB = [&] (int n) { return std::vector<double> ((size_t) n, 0.0); };
        Pm = vB (B); noise = vB (B); subMin = vB (B); Gprev = vB (B); gamPrev = vB (B); Gs = vB (B); noiseM = vB (B); nUse = vB (B);
        G = vB (B); Gw = vB (B); Gf = vB (B); cs = vB (B + 1); pw = vB (B);
        mins.assign ((size_t) kSub, std::vector<double> ((size_t) B, 1e30));
        kStep = 1.0 / (0.03 * fs);
        reset();
    }
    void reset()
    {
        std::fill (inL.begin(), inL.end(), 0.0f); std::fill (inR.begin(), inR.end(), 0.0f);
        std::fill (accL.begin(), accL.end(), 0.0f); std::fill (accR.begin(), accR.end(), 0.0f);
        std::fill (dlyL.begin(), dlyL.end(), 0.0f); std::fill (dlyR.begin(), dlyR.end(), 0.0f);
        std::fill (Pm.begin(), Pm.end(), 0.0); std::fill (noise.begin(), noise.end(), 1e-12); std::fill (subMin.begin(), subMin.end(), 1e30);
        std::fill (Gprev.begin(), Gprev.end(), 1.0); std::fill (gamPrev.begin(), gamPrev.end(), 1.0); std::fill (Gs.begin(), Gs.end(), 1.0);
        std::fill (noiseM.begin(), noiseM.end(), 0.0); std::fill (nUse.begin(), nUse.end(), 1e-12);
        for (auto& m : mins) std::fill (m.begin(), m.end(), 1e30);
        subPos = subCnt = frame = quietCnt = 0; brS = 0.0; inPos = 0; hopCnt = 0; outPos = 0; dPos = 0; k = 0.0; redDb = 0.0;
    }
    int latencySamples() const { return F - 1; }
    double reductionDb() const { return redDb; }
    double breathiness() const { return brS; }

    // amount 0..1 (0 = aus, Signal nur verzögert). deltaL/R (optional): genau das Herausgenommene
    void process (float* L, float* R, int n, double amount, bool on, float* deltaL = nullptr, float* deltaR = nullptr)
    {
        if (F <= 0 || inL.empty()) return;
        amt = std::clamp (amount, 0.0, 1.0);
        const double kT = (on && amt > 0.001) ? std::min (1.0, amt / 0.1) : 0.0;
        const int D2 = 2 * F;
        double eIn = 0.0, eOut = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float xl = L[i], xr = R != nullptr ? R[i] : xl;
            inL[(size_t) inPos] = xl; inR[(size_t) inPos] = xr; inPos = (inPos + 1) % F;
            dlyL[(size_t) dPos] = xl; dlyR[(size_t) dPos] = xr;
            if (++hopCnt >= H) { hopCnt = 0; if (k > 0.0 || kT > 0.0) processFrame(); else passFrame(); }
            // Ausgabe: fertig aufaddierte Samples (Latenz = F - 1)
            const float yl = accL[(size_t) outPos], yr = accR[(size_t) outPos];
            accL[(size_t) outPos] = 0.0f; accR[(size_t) outPos] = 0.0f;
            outPos = (outPos + 1) % D2;
            const int rp = (dPos - (F - 1) + D2) % D2;
            const float dl = dlyL[(size_t) rp], dr = dlyR[(size_t) rp];
            dPos = (dPos + 1) % D2;
            k += std::clamp (kT - k, -kStep, kStep);
            const float ol = (float) (dl + k * (yl - dl)), orr = (float) (dr + k * (yr - dr));
            L[i] = ol; if (R != nullptr) R[i] = orr;
            if (deltaL != nullptr) deltaL[i] = dl - ol;
            if (deltaR != nullptr) deltaR[i] = dr - orr;
            eIn += (double) dl * dl + (double) dr * dr; eOut += (double) ol * ol + (double) orr * orr;
        }
        const double rd = eIn > 1e-12 ? 10.0 * std::log10 ((eOut + 1e-20) / eIn) : 0.0;
        redDb += 0.3 * (std::min (0.0, rd) - redDb);
    }

private:
    static constexpr int kSub = 20;   // 20 Teilfenster à 0,25 s = 5 s Rauschsuche
    double fs = 48000, amt = 0, brS = 0, k = 0, kStep = 0.001, redDb = 0;
    int F = 0, H = 0, B = 0, subLen = 1, subPos = 0, subCnt = 0, frame = 0, quietCnt = 0, inPos = 0, hopCnt = 0, outPos = 0, dPos = 0;
    std::vector<float> win, inL, inR, accL, accR, dlyL, dlyR;
    std::vector<int> bitrev;
    std::vector<std::complex<float>> tw, Z, A;
    std::vector<double> Pm, noise, subMin, Gprev, gamPrev, Gs, noiseM, nUse, G, Gw, Gf, cs, pw;
    std::vector<std::vector<double>> mins;

    void fft (std::vector<std::complex<float>>& a, bool inv)
    {
        for (int i = 0; i < F; ++i) { const int j = bitrev[(size_t) i]; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
        for (int len = 2; len <= F; len <<= 1)
        {
            const int half = len / 2, step = F / len;
            for (int i = 0; i < F; i += len)
                for (int j = 0; j < half; ++j)
                {
                    std::complex<float> w = tw[(size_t) (j * step)]; if (inv) w = std::conj (w);
                    const auto u = a[(size_t) (i + j)], v = a[(size_t) (i + j + half)] * w;
                    a[(size_t) (i + j)] = u + v; a[(size_t) (i + j + half)] = u - v;
                }
        }
        if (inv) { const float s = 1.0f / (float) F; for (auto& c : a) c *= s; }
    }

    // Aus (und vollständig ausgeblendet): Eingang unverändert in den Ausgabepuffer (gleiche Latenz), Statistik läuft weiter
    void passFrame()
    {
        analyse();
        const int D2 = 2 * F; const float s = (float) (2.0 * H / F);
        for (int t = 0; t < F; ++t)
        {
            const int src = (inPos + t) % F;
            const float w2 = win[(size_t) t] * win[(size_t) t] * s;
            const int dst = (outPos + t) % D2;
            accL[(size_t) dst] += inL[(size_t) src] * w2; accR[(size_t) dst] += inR[(size_t) src] * w2;
        }
    }

    void analyse()
    {
        for (int t = 0; t < F; ++t) { const int src = (inPos + t) % F; Z[(size_t) t] = { inL[(size_t) src] * win[(size_t) t], inR[(size_t) src] * win[(size_t) t] }; }
        fft (Z, false);
        double tot = 0.0;
        for (int b = 0; b < B; ++b)
        {   // Kanäle trennen: X0 = (Z[b] + conj Z[F-b]) / 2, X1 = (Z[b] - conj Z[F-b]) / 2i
            const auto zb = Z[(size_t) b], zn = std::conj (Z[(size_t) ((F - b) % F)]);
            const auto x0 = 0.5f * (zb + zn), x1 = 0.5f * (zb - zn);
            pw[(size_t) b] = 0.5 * ((double) std::norm (x0) + (double) std::norm (x1));
            tot += pw[(size_t) b];
        }
        if (tot < 1e-12) return;                    // digitale Stille (Transport steht): Statistik nicht verfälschen
        // Stimmhaftigkeit aus der Autokorrelation des Spektrums
        std::fill (A.begin(), A.end(), std::complex<float> {});
        const int b60 = (int) (60.0 * F / fs), b5k = (int) (5000.0 * F / fs);
        for (int b = b60; b < b5k; ++b) { A[(size_t) b] = (float) pw[(size_t) b]; A[(size_t) (F - b)] = (float) pw[(size_t) b]; }
        fft (A, true);
        vRaw = peakRatio();
        if (vRaw < 0.5) ++quietCnt;
        for (int b = 0; b < B; ++b)
        {
            Pm[(size_t) b] = frame == 0 ? pw[(size_t) b] : 0.92 * Pm[(size_t) b] + 0.08 * pw[(size_t) b];
            subMin[(size_t) b] = std::min (subMin[(size_t) b], Pm[(size_t) b]);
        }
        if (++subCnt >= subLen)
        {   // Teilfenster ohne genug stimmlose Momente (durchgehend gesungen) zählt nicht
            if (quietCnt * 2 >= subLen) mins[(size_t) subPos] = subMin; else std::fill (mins[(size_t) subPos].begin(), mins[(size_t) subPos].end(), 1e30);
            subPos = (subPos + 1) % kSub; subCnt = 0; quietCnt = 0;
            for (int b = 0; b < B; ++b)
            {
                double m = 1e30; for (auto& mm : mins) m = std::min (m, mm[(size_t) b]);
                if (m < 1e29) noise[(size_t) b] = (noise[(size_t) b] > 1e-11 && m > noise[(size_t) b] * 1.12) ? noise[(size_t) b] * 1.12 : m;   // steigt langsam, fällt sofort
                subMin[(size_t) b] = 1e30;
            }
        }
        if (frame < subLen && frame > 0) for (int b = 0; b < B; ++b) noise[(size_t) b] += (subMin[(size_t) b] * 1.8 - noise[(size_t) b]) / (frame + 1);
        for (int b = 0; b < B; ++b)
        {
            const double fl = noise[(size_t) b]; double& nm = noiseM[(size_t) b];
            if (nm <= 0.0) nm = 2.0 * fl;
            if (vRaw < 0.5 && pw[(size_t) b] < 4.0 * nm) nm = 0.96 * nm + 0.04 * pw[(size_t) b];
            nm = std::clamp (nm, fl, 8.0 * fl + 1e-20);
        }
        ++frame;
    }

    double peakRatio() const
    {
        const double r0 = (double) A[0].real() + 1e-30; double m = 0.0;
        const int k0 = (int) (fs / 1000.0), k1 = std::min (F / 2, (int) (fs / 70.0));
        for (int kk = k0; kk <= k1; ++kk) m = std::max (m, (double) A[(size_t) kk].real() / r0);
        return m;
    }

    double vRaw = 0.0;

    void processFrame()
    {
        analyse();
        const double ov = 1.2 + 1.6 * amt;
        const double gMin = std::pow (10.0, (-6.0 - 22.0 * amt) / 20.0);
        for (int b = 0; b < B; ++b) nUse[(size_t) b] = ov * noiseM[(size_t) b] + 1e-20;
        for (int b = 0; b < B; ++b)
        {
            const double gam = pw[(size_t) b] / nUse[(size_t) b];
            const double xi = std::max (0.94 * Gprev[(size_t) b] * Gprev[(size_t) b] * gamPrev[(size_t) b] + 0.06 * std::max (gam - 1.0, 0.0), 1e-3);
            G[(size_t) b] = std::max (gMin, std::sqrt (xi / (1.0 + xi)));   // sanftere Kurve: Stimme wird praktisch nicht angetastet
            gamPrev[(size_t) b] = gam; Gprev[(size_t) b] = G[(size_t) b];
        }
        // ATMER: über dem Rauschen (800 Hz – 6 kHz), aber ohne Tonhöhe
        double br = 0.0;
        {
            std::fill (A.begin(), A.end(), std::complex<float> {});
            const int b60 = (int) (60.0 * F / fs), b5k = (int) (5000.0 * F / fs);
            for (int b = b60; b < b5k; ++b) { const float e = (float) std::max (pw[(size_t) b] - nUse[(size_t) b], 0.0); A[(size_t) b] = e; A[(size_t) (F - b)] = e; }
            fft (A, true);
            const double rMax = peakRatio();
            double eh = 0, nh = 0;
            for (int b = (int) (800.0 * F / fs); b < (int) (6000.0 * F / fs); ++b) { eh += pw[(size_t) b]; nh += noiseM[(size_t) b]; }
            const double snrH = 10.0 * std::log10 ((eh + 1e-20) / (nh + 1e-20));
            br = std::clamp ((0.55 - rMax) / 0.25, 0.0, 1.0) * std::clamp ((snrH - 1.5) / 3.5, 0.0, 1.0);
        }
        brS = br > brS ? 0.6 * brS + 0.4 * br : 0.95 * brS + 0.05 * br;
        if (brS > 0.01)
        {
            cs[0] = 0.0; for (int b = 0; b < B; ++b) cs[(size_t) b + 1] = cs[(size_t) b] + G[(size_t) b];
            const double binHz = fs / F;
            for (int b = 0; b < B; ++b)
            {
                const int w = std::max ((int) std::round (3.0 * 23.4 / binHz), (int) (0.12 * b));
                const int lo = std::max (0, b - w), hi = std::min (B - 1, b + w);
                Gw[(size_t) b] = (cs[(size_t) hi + 1] - cs[(size_t) lo]) / (hi - lo + 1);
            }
            const double gB = std::pow (10.0, (-3.0 - 3.0 * amt) / 20.0);
            for (int b = 0; b < B; ++b) G[(size_t) b] = (1.0 - brS) * G[(size_t) b] + brS * std::max (Gw[(size_t) b], gB);
        }
        const int sw = std::max (2, (int) std::round (2.0 * F / 2048.0));   // gleiche Glättungsbreite in Hz bei jeder Samplerate
        for (int b = 0; b < B; ++b)
        {
            double s = 0, w = 0;
            for (int d = -sw; d <= sw; ++d) { const int c = std::clamp (b + d, 0, B - 1); const double ww = sw + 1 - std::abs (d); s += ww * G[(size_t) c]; w += ww; }
            Gf[(size_t) b] = s / w;
            if (pw[(size_t) b] > 4.0 * nUse[(size_t) b]) Gf[(size_t) b] = std::max (Gf[(size_t) b], G[(size_t) b]);   // klare Stimm-Linien nicht von Nachbarn mit runterziehen
        }
        const double up = 1.0 - 0.6 * brS, dn = 0.3 - 0.18 * brS;
        for (int b = 0; b < B; ++b) Gs[(size_t) b] += (Gf[(size_t) b] > Gs[(size_t) b] ? up : dn) * (Gf[(size_t) b] - Gs[(size_t) b]);
        // Gewinn auf das kombinierte Spektrum (reell und symmetrisch -> wirkt auf beide Kanäle getrennt)
        for (int b = 0; b < B; ++b)
        {
            const float g = (float) Gs[(size_t) b];
            Z[(size_t) b] *= g;
            if (b > 0 && b < F / 2) Z[(size_t) (F - b)] *= g;
        }
        fft (Z, true);
        const int D2 = 2 * F; const float s = (float) (2.0 * H / F);
        for (int t = 0; t < F; ++t)
        {
            const int dst = (outPos + t) % D2;
            accL[(size_t) dst] += Z[(size_t) t].real() * win[(size_t) t] * s;
            accR[(size_t) dst] += Z[(size_t) t].imag() * win[(size_t) t] * s;
        }
    }
};

} // namespace km
