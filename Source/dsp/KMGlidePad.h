// KieseMusic Vocal Push – GLIDE PAD (Synth-Anteil des Akkord-Halls)
//   Der Gesang füttert die Hall-Energie (baut sich beim Singen auf, klingt danach aus).
//   Klangfarbe live aus der Stimme (Vokal-Hülle per Cepstrum), im Ausklang eingefroren und langsam dunkler.
//   Tonbildung ruhig wie ein Synth: 5 Stimmen (Bass + 4 enge Oberstimmen), leicht schwebend (3 verstimmte Kopien),
//   gleiten in weicher S-Kurve zum nächstgelegenen Akkordton. Danach ein eigener diffuser Hall.
#pragma once
#include "KMDsp.h"
#include "KMChordVerb.h"
#include <array>
#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

namespace km::cverb
{
class GlidePad
{
public:
    static constexpr int kVoices = 5, kUni = 3, kMaxH = 48, kF = 2048, kHop = 256, kBlock = 32;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        ring.assign ((size_t) kF, 0.0f); rpos = 0; hopCount = 0;
        win.resize ((size_t) kF); for (int i = 0; i < kF; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / kF));
        envDb.assign ((size_t) kF / 2 + 1, -90.0f); envInit = false;
        bufA.assign ((size_t) kF, {}); bufB.assign ((size_t) kF, {});
        tw.resize ((size_t) kF / 2); for (int i = 0; i < kF / 2; ++i) tw[(size_t) i] = std::polar (1.0, -2.0 * kPi * i / kF);
        hall.prepare (fs); hall.configure (0.75, 3.0, 0.5, 1.6); hall.setEarly (0.1);
        inPw = 0; E = 0; blockPos = 0; level = 0;
        for (auto& v : osc) for (auto& u : v) for (auto& o : u) { o.re = 1.0f; o.im = 0.0f; o.cr = 1.0f; o.ci = 0.0f; o.a = 0.0f; o.da = 0.0f; }
        // Startphasen streuen (sonst klingt der Einsatz wie ein Klick)
        unsigned s = 12345u;
        for (auto& v : osc) for (auto& u : v) for (auto& o : u) { s = s * 1664525u + 1013904223u; const double p = (s >> 8) * (2.0 * kPi / 16777216.0); o.re = (float) std::cos (p); o.im = (float) std::sin (p); }
        driftPh = 0;
        rmsC = 1.0 / (0.02 * fs);
        setSize (0.6);
    }
    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f); rpos = 0; hopCount = 0;
        std::fill (envDb.begin(), envDb.end(), -90.0f); envInit = false;
        hall.reset(); inPw = 0; E = 0; blockPos = 0; level = 0;
        for (auto& v : osc) for (auto& u : v) for (auto& o : u) { o.a = 0.0f; o.da = 0.0f; }
        nH.fill (0); for (auto& u : nHu) u.fill (0);
    }
    void setSize (double size)
    {
        const double rt60 = 2.5 + 3.0 * std::clamp (size, 0.0, 1.0);
        decay = std::pow (10.0, -3.0 / (rt60 * fs));
        hall.configure (0.6 + 0.3 * size, 1.8 + 2.0 * size, 0.5, 1.6);
    }
    bool active() const { return level > 1.0e-7 || E > 1.0e-10; }

    // x: Lead (zeitgleich mit den Hall-Stimmen gelesen), notes: Zieltöne (MIDI) der 5 Stimmen, Bass = notes[0]
    inline void process (double x, const std::array<double, kVoices>& notes, double& outL, double& outR)
    {
        ring[(size_t) rpos] = (float) x; rpos = (rpos + 1) & (kF - 1);
        inPw += rmsC * (x * x - inPw);
        if (++hopCount >= kHop) { hopCount = 0; analyse(); }
        E = E * decay + (1.0 - decay) * 60.0 * x * x;          // Hall-Energie: Gesang füttert, danach Ausklang
        if (blockPos == 0) updateBlock (notes);
        blockPos = (blockPos + 1) % kBlock;

        double L = 0, R = 0;
        for (int j = 0; j < kVoices; ++j)
        {
            float y = 0.0f;
            const int nh = nH[(size_t) j];
            for (int u = 0; u < kUni; ++u)
            {
                auto* o = osc[(size_t) j][(size_t) u].data();
                for (int h = 0; h < nh; ++h)
                {
                    const float re = o[h].re * o[h].cr - o[h].im * o[h].ci;
                    const float im = o[h].re * o[h].ci + o[h].im * o[h].cr;
                    o[h].re = re; o[h].im = im;
                    o[h].a += o[h].da;
                    y += o[h].a * im;
                }
            }
            const double pan = j == 0 ? 0.0 : (j - 2.5) / 1.5 * 0.7;
            L += y * (1.0 - std::max (0.0, pan)); R += y * (1.0 + std::min (0.0, pan));
        }
        double hl = 0, hr = 0;
        hall.process (L, R, hl, hr);
        outL = 0.45 * L + 0.9 * hl; outR = 0.45 * R + 0.9 * hr;
        level = 0.9995 * level + 0.0005 * (std::abs (outL) + std::abs (outR));
    }

private:
    struct Osc { float re, im, cr, ci, a, da; };
    static constexpr double kPi = 3.14159265358979323846;

    void fft (std::vector<std::complex<double>>& a, bool inv)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[i], a[j]); }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const size_t step = n / len;
            for (size_t i = 0; i < n; i += len)
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const auto w = inv ? std::conj (tw[k * step]) : tw[k * step];
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v; a[i + k + len / 2] = u - v;
                }
        }
        if (inv) for (auto& c : a) c /= (double) n;
    }
    // Vokal-Hülle (Cepstrum, ~30 Koeffizienten) aus den letzten 2048 Samples; ohne Gesang: einfrieren und dunkler werden
    void analyse()
    {
        if (inPw > 1.0e-5)
        {
            for (int k = 0; k < kF; ++k) bufA[(size_t) k] = ring[(size_t) ((rpos + k) & (kF - 1))] * win[(size_t) k];
            fft (bufA, false);
            for (int k = 0; k < kF; ++k) bufB[(size_t) k] = std::log (std::abs (bufA[(size_t) k]) + 1.0e-9);
            fft (bufB, true);
            constexpr int L = 30;
            for (int k = L; k < kF - L; ++k) bufB[(size_t) k] = 0.0;
            fft (bufB, false);
            const float al = envInit ? 0.25f : 1.0f; envInit = true;
            for (int k = 0; k <= kF / 2; ++k) envDb[(size_t) k] += al * ((float) (8.685889638 * bufB[(size_t) k].real()) - envDb[(size_t) k]);
        }
        else if (envInit)
        {
            const double binHz = fs / kF;
            for (int k = 0; k <= kF / 2; ++k) envDb[(size_t) k] -= (float) (0.004 * (k * binHz / 1000.0) * (kHop / 256.0));
        }
    }
    // alle 32 Samples: Frequenzen (Glide) und Obertonstärken neu, Stärken gleiten linear über den Block
    void updateBlock (const std::array<double, kVoices>& notes)
    {
        driftPh += 2.0 * kPi * 0.13 * kBlock / fs;
        const double binPerHz = kF / fs;
        const double amp = std::sqrt (E) / std::sqrt ((double) kUni);
        std::array<float, kMaxH> a {};
        for (int j = 0; j < kVoices; ++j)
        {
            const double f0 = 440.0 * std::pow (2.0, (notes[(size_t) j] - 69.0) / 12.0);
            int nh = 0; double sumV = 0, sumS = 0;
            std::array<double, kMaxH> v {};
            for (int h = 1; h <= kMaxH; ++h)
            {
                const double fh = f0 * h; if (fh > std::min (11000.0, 0.45 * fs)) break;
                nh = h;
                v[(size_t) h - 1] = std::pow (10.0, envDb[(size_t) std::min (kF / 2, (int) std::lround (fh * binPerHz))] / 10.0);
                sumV += v[(size_t) h - 1]; sumS += 1.0 / (h * h);
            }
            const double g = amp * (j == 0 ? 0.55 : 0.5);
            for (int h = 1; h <= nh; ++h)
            {
                const double w = (1.0 - kSynth) * v[(size_t) h - 1] / (sumV + 1.0e-30) + kSynth * (1.0 / (h * h)) / sumS;   // Stimme + Synth-Neigung
                a[(size_t) h - 1] = (float) (g * std::sqrt (w));
            }
            for (int u = 0; u < kUni; ++u)
            {
                const double det = (u - (kUni - 1) * 0.5) * 0.11 + 0.03 * std::sin (driftPh + u * 2.1 + j);
                const double ff = f0 * std::pow (2.0, det / 12.0);
                auto& vo = osc[(size_t) j][(size_t) u];
                for (int h = 0; h < kMaxH; ++h)
                {
                    auto& o = vo[(size_t) h];
                    const float target = h < nh ? a[(size_t) h] : 0.0f;
                    o.da = (target - o.a) / kBlock;
                    if (h < nh || o.a != 0.0f)
                    {
                        const double inc = 2.0 * kPi * ff * (h + 1) / fs;
                        o.cr = (float) std::cos (inc); o.ci = (float) std::sin (inc);
                        const float m = 1.0f / std::sqrt (o.re * o.re + o.im * o.im);   // Betrag 1 halten
                        o.re *= m; o.im *= m;
                    }
                }
                // ausklingende Obertöne oberhalb der neuen Grenze noch einen Block mitrechnen
                int hh = nh; while (hh < kMaxH && vo[(size_t) hh].a != 0.0f) ++hh;
                nHu[(size_t) j][(size_t) u] = hh;
            }
            nH[(size_t) j] = std::max ({ nHu[(size_t) j][0], nHu[(size_t) j][1], nHu[(size_t) j][2] });
        }
    }

    static constexpr double kSynth = 0.55;     // Mischung der Obertöne: 0 = reine Stimm-Hülle, 1 = Synth (Sägezahn-artig)
    double fs = 48000, inPw = 0, E = 0, decay = 0.9999, rmsC = 0.001, driftPh = 0, level = 0;
    std::vector<float> ring, win, envDb; int rpos = 0, hopCount = 0; bool envInit = false;
    std::vector<std::complex<double>> bufA, bufB, tw;
    std::array<std::array<std::array<Osc, kMaxH>, kUni>, kVoices> osc {};
    std::array<int, kVoices> nH {};
    std::array<std::array<int, kUni>, kVoices> nHu {};
    int blockPos = 0;
    LushHall hall;
};
}
