// KieseMusic Vocal Push – Hall-Algorithmen für den CHORD REVERB
//   LushHall:  16-Linien-Hall mit Eingangsdiffusion, frühen Reflexionen, langsamer Modulation (kein Metall-Klingeln),
//              frequenzabhängigem Ausklang (warm) und "Release" (Ausklang auf Kommando schnell ausblenden)
//   SilkPlate: klassische Plate-Topologie (seidig, dicht)
//   GrainShifter: weicher Tonhöhen-Versatz für diffuse Hall-Fahnen (zwei überblendete Lesezeiger)
#pragma once
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>

namespace km::cverb
{
constexpr double kPi = 3.14159265358979323846;

struct Line
{
    std::vector<float> b; int mask = 0, pos = 0;
    void prepare (int n) { int s = 1; while (s < n + 8) s <<= 1; b.assign ((size_t) s, 0.0f); mask = s - 1; pos = 0; }
    void reset() { std::fill (b.begin(), b.end(), 0.0f); pos = 0; }
    inline void push (double x) { b[(size_t) pos] = (float) x; pos = (pos + 1) & mask; }
    inline double tap (int d) const { return b[(size_t) ((pos - 1 - d) & mask)]; }
    inline double read (double d) const
    {
        const double rp = (double) pos - 1.0 - d; const int i = (int) std::floor (rp); const double f = rp - i;
        const double y0 = b[(size_t) ((i - 1) & mask)], y1 = b[(size_t) (i & mask)], y2 = b[(size_t) ((i + 1) & mask)], y3 = b[(size_t) ((i + 2) & mask)];
        const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
};

// Allpass (Schroeder), optional moduliert, mit Abgriffen im Inneren
struct AP
{
    Line d; double len = 1, g = 0.6;
    void prepare (int maxLen) { d.prepare (maxLen + 64); }
    void reset() { d.reset(); }
    inline double process (double x, double mod = 0.0)
    {
        const double o = mod != 0.0 ? d.read (len - 1 + mod) : d.tap ((int) len - 1);
        const double node = x + g * o;     // Knoten
        d.push (node);
        return o - g * node;
    }
};

//==============================================================================
class LushHall
{
public:
    static constexpr int N = 16;
    void prepare (double f)
    {
        fs = f;
        for (auto& l : lines) l.prepare ((int) (0.125 * 1.6 * fs) + 64);
        static const double apL[6] = { 1.93, 2.87, 4.77, 3.59, 12.73, 9.30 }, apR[6] = { 2.11, 3.07, 5.03, 3.81, 13.41, 8.71 };
        for (int k = 0; k < 6; ++k)
        {
            inL[(size_t) k].prepare ((int) (0.02 * fs)); inR[(size_t) k].prepare ((int) (0.02 * fs));
            inL[(size_t) k].len = apL[k] * 0.001 * fs; inR[(size_t) k].len = apR[k] * 0.001 * fs;
            inL[(size_t) k].g = inR[(size_t) k].g = k < 4 ? 0.7 : 0.62;
        }
        er.prepare ((int) (0.09 * fs));
        for (int i = 0; i < N; ++i)
        {
            const double rate = 0.11 + 0.83 * std::fmod (i * 0.618034, 1.0);   // 0.11 … 0.94 Hz, alle verschieden
            const double w = 2 * kPi * rate / fs; rotC[(size_t) i] = std::cos (w); rotS[(size_t) i] = std::sin (w);
            const double p0 = i * 2.39996; mc[(size_t) i] = std::cos (p0); ms[(size_t) i] = std::sin (p0);
        }
        configure (0.6, 3.0, 0.45, 1.0);
        reset();
    }
    void reset()
    {
        for (auto& l : lines) l.reset();
        for (auto& a : inL) a.reset();
        for (auto& a : inR) a.reset();
        er.reset(); st.fill (0.0); gCur = gTgt; pCur = pTgt; relMul = relTgt = 1.0; level = 0;
    }
    // size 0..1, rt (s), hf = Verhältnis Höhen-Nachhall/Grund-Nachhall (klein = warm), mod 0..2
    void configure (double size, double rt, double hf, double mod)
    {
        if (std::abs (size - cSize) < 1e-4 && std::abs (rt - cRt) < 1e-4 && std::abs (hf - cHf) < 1e-4 && std::abs (mod - cMod) < 1e-4) return;
        cSize = size; cRt = rt; cHf = hf; cMod = mod;
        static const double base[N] = { 31.7, 37.9, 41.3, 46.1, 51.7, 55.9, 61.3, 66.7, 71.9, 77.3, 83.1, 89.9, 95.3, 101.9, 109.1, 116.3 };
        const double sc = 0.65 + 0.85 * std::clamp (size, 0.0, 1.0);
        for (int i = 0; i < N; ++i) len[(size_t) i] = base[i] * 0.001 * sc * fs;
        modDepth = mod * 0.00045 * fs;            // ca. ±0,45 ms – breitet die Moden, ohne zu leiern
        updateGains();
    }
    // Ausklang schnell ausblenden (Akkordwechsel): k = 1 normal, k < 1 kürzer
    void setRelease (double k) { relTgt = std::clamp (k, 0.02, 1.0); }
    void setEarly (double g) { erGain = g; }      // Anteil der frühen Reflexionen (0 = nur dichte Fahne)
    inline void process (double xl, double xr, double& oL, double& oR)
    {
        if (std::abs (relMul - relTgt) > 1e-4) { relMul += (relTgt - relMul) * 0.0015; if ((++relCnt & 63) == 0) updateGains(); }
        double a = xl, b = xr;
        for (auto& ap : inL) a = ap.process (a);
        for (auto& ap : inR) b = ap.process (b);
        // frühe Reflexionen (Raumgefühl, Nähe)
        er.push (0.5 * (xl + xr));
        static const double erMs[10] = { 7.1, 11.3, 15.7, 19.9, 24.7, 29.3, 34.1, 41.9, 49.3, 58.7 };
        double eL = 0, eR = 0;
        for (int k = 0; k < 10; ++k)
        {
            const double v = er.tap ((int) (erMs[k] * 0.001 * fs)) * (0.55 - 0.045 * k);
            if (k & 1) { eL += 0.4 * v; eR += v; } else { eL += v; eR += 0.4 * v; }
        }
        std::array<double, N> s {};
        for (int i = 0; i < N; ++i)
        {
            // Modulation (Quadratur-Oszillator)
            const double c = mc[(size_t) i] * rotC[(size_t) i] - ms[(size_t) i] * rotS[(size_t) i];
            ms[(size_t) i] = ms[(size_t) i] * rotC[(size_t) i] + mc[(size_t) i] * rotS[(size_t) i]; mc[(size_t) i] = c;
            const double y = lines[(size_t) i].read (len[(size_t) i] + modDepth * (1.0 + ms[(size_t) i]));
            gCur[(size_t) i] += 0.002 * (gTgt[(size_t) i] - gCur[(size_t) i]);
            pCur[(size_t) i] += 0.002 * (pTgt[(size_t) i] - pCur[(size_t) i]);
            st[(size_t) i] = y * gCur[(size_t) i] * (1.0 - pCur[(size_t) i]) + st[(size_t) i] * pCur[(size_t) i];   // warmer Ausklang
            s[(size_t) i] = st[(size_t) i];
        }
        if ((++normCnt & 1023) == 0) { renorm(); }
        // linke Ausgänge aus den geraden, rechte aus den ungeraden Linien (dekorreliert, mono-kompatibel)
        double tl = 0, tr = 0;
        for (int i = 0; i < N; i += 2) { tl += s[(size_t) i] * ((i & 2) ? -1 : 1); tr += s[(size_t) i + 1] * ((i & 4) ? -1 : 1); }
        // Hadamard-Mischung (energieerhaltend)
        for (int h = 1; h < N; h <<= 1)
            for (int i = 0; i < N; i += 2 * h)
                for (int j = i; j < i + h; ++j) { const double u = s[(size_t) j], v = s[(size_t) j + h]; s[(size_t) j] = u + v; s[(size_t) j + h] = u - v; }
        static const int sIn[N] = { 1, 1, -1, 1, -1, -1, 1, -1, 1, -1, -1, 1, 1, 1, -1, -1 };
        for (int i = 0; i < N; ++i) lines[(size_t) i].push (s[(size_t) i] * 0.25 + ((i & 1) ? b : a) * 0.35 * sIn[i]);
        oL = 0.4 * tl + erGain * eL; oR = 0.4 * tr + erGain * eR;
        level += 0.0005 * (std::abs (oL) + std::abs (oR) - level);
    }
    double level = 0;
private:
    void updateGains()
    {
        const double rt = std::max (0.08, cRt * relMul);
        const double hfr = std::clamp (cHf, 0.15, 1.0);
        for (int i = 0; i < N; ++i)
        {
            const double gDc = std::pow (10.0, -3.0 * len[(size_t) i] / (rt * fs));
            const double gHf = std::pow (10.0, -3.0 * len[(size_t) i] / (rt * hfr * fs));
            const double r = gHf / gDc;
            gTgt[(size_t) i] = gDc; pTgt[(size_t) i] = (1.0 - r) / (1.0 + r);
        }
    }
    void renorm() { for (int i = 0; i < N; ++i) { const double n = std::sqrt (mc[(size_t) i] * mc[(size_t) i] + ms[(size_t) i] * ms[(size_t) i]); mc[(size_t) i] /= n; ms[(size_t) i] /= n; } }
    double fs = 48000, modDepth = 10, cSize = -1, cRt = -1, cHf = -1, cMod = -1, relMul = 1, relTgt = 1, erGain = 0.35;
    int relCnt = 0, normCnt = 0;
    std::array<Line, N> lines; std::array<AP, 6> inL, inR; Line er;
    std::array<double, N> len {}, gTgt {}, pTgt {}, gCur {}, pCur {}, st {}, rotC {}, rotS {}, mc {}, ms {};
};

//==============================================================================
class SilkPlate
{
public:
    void prepare (double f)
    {
        fs = f; k = fs / 29761.0;
        static const int inLen[4] = { 142, 107, 379, 277 };
        for (int i = 0; i < 4; ++i) { inAp[(size_t) i].prepare ((int) (inLen[i] * k) + 4); inAp[(size_t) i].len = inLen[i] * k; inAp[(size_t) i].g = i < 2 ? 0.75 : 0.625; }
        const double mx = 1.35;
        apL1.prepare ((int) ((672 + 40) * k * mx)); apR1.prepare ((int) ((908 + 40) * k * mx));
        apL2.prepare ((int) (1800 * k * mx)); apR2.prepare ((int) (2656 * k * mx));
        dL1.prepare ((int) (4453 * k * mx)); dL2.prepare ((int) (3720 * k * mx)); dR1.prepare ((int) (4217 * k * mx)); dR2.prepare ((int) (3163 * k * mx));
        configure (0.6, 2.4, 0.5);
        reset();
    }
    void reset() { for (auto& a : inAp) a.reset(); apL1.reset(); apR1.reset(); apL2.reset(); apR2.reset(); dL1.reset(); dL2.reset(); dR1.reset(); dR2.reset();
                   zL = zR = bw = fbL = fbR = 0; ph = 0; relMul = relTgt = 1; level = 0; }
    void configure (double size, double rt, double hf)
    {
        if (std::abs (size - cSize) < 1e-4 && std::abs (rt - cRt) < 1e-4 && std::abs (hf - cHf) < 1e-4) return;
        cSize = size; cRt = rt; cHf = hf;
        sc = 0.8 + 0.5 * std::clamp (size, 0.0, 1.0);
        apL1.len = 672 * k * sc; apR1.len = 908 * k * sc; apL2.len = 1800 * k * sc; apR2.len = 2656 * k * sc;
        lL1 = 4453 * k * sc; lL2 = 3720 * k * sc; lR1 = 4217 * k * sc; lR2 = 3163 * k * sc;
        apL1.g = -0.70; apR1.g = -0.70; apL2.g = 0.5; apR2.g = 0.5;
        damp = std::clamp (0.75 - 0.7 * hf, 0.05, 0.8);
        updateDecay();
    }
    void setRelease (double kk) { relTgt = std::clamp (kk, 0.02, 1.0); }
    inline void process (double xl, double xr, double& oL, double& oR)
    {
        if (std::abs (relMul - relTgt) > 1e-4) { relMul += (relTgt - relMul) * 0.0015; updateDecay(); }
        double x = 0.5 * (xl + xr);
        bw += 0.55 * (x - bw); x = bw;
        for (auto& a : inAp) x = a.process (x);
        ph += 2 * kPi * 0.9 / fs; if (ph > 2 * kPi) ph -= 2 * kPi;
        const double exc = 12.0 * k;
        // linke Tankhälfte
        double l = apL1.process (x + decay * fbR, exc * std::sin (ph));
        dL1.push (l); l = dL1.read (lL1);
        zL += (1.0 - damp) * (l - zL); l = zL * decay;
        l = apL2.process (l); dL2.push (l);
        // rechte Tankhälfte
        double r = apR1.process (x + decay * fbL, exc * std::cos (ph));
        dR1.push (r); r = dR1.read (lR1);
        zR += (1.0 - damp) * (r - zR); r = zR * decay;
        r = apR2.process (r); dR2.push (r);
        fbL = dL2.read (lL2); fbR = dR2.read (lR2);
        auto t = [&] (const Line& d, double s) { return d.tap ((int) (s * k * sc)); };
        oL = 0.6 * (t (dR1, 266) + t (dR1, 2974) - t (apR2.d, 1913) + t (dR2, 1996) - t (dL1, 1990) - t (apL2.d, 187) - t (dL2, 1066));
        oR = 0.6 * (t (dL1, 353) + t (dL1, 3627) - t (apL2.d, 1228) + t (dL2, 2673) - t (dR1, 2111) - t (apR2.d, 335) - t (dR2, 121));
        level += 0.0005 * (std::abs (oL) + std::abs (oR) - level);
    }
    double level = 0;
private:
    void updateDecay() { const double seg = 0.181 * sc; decay = std::min (0.985, std::pow (10.0, -3.0 * seg / std::max (0.1, cRt * relMul))); }
    double fs = 48000, k = 1.6, sc = 1, damp = 0.3, decay = 0.7, zL = 0, zR = 0, bw = 0, fbL = 0, fbR = 0, ph = 0, cSize = -1, cRt = -1, cHf = -1, relMul = 1, relTgt = 1;
    double lL1 = 0, lL2 = 0, lR1 = 0, lR2 = 0;
    std::array<AP, 4> inAp; AP apL1, apR1, apL2, apR2; Line dL1, dL2, dR1, dR2;
};

//==============================================================================
// Weicher Tonhöhen-Versatz für Hall-Fahnen: zwei Lesezeiger, leistungskomplementär überblendet.
// Ohne Versatz wird direkt durchgereicht (keine Verzögerung); beim Einsetzen weich übergeblendet.
class GrainShifter
{
public:
    void prepare (double f) { fs = f; W = 0.075 * fs; buf.prepare ((int) (W + 16)); reset(); }
    void reset() { buf.reset(); ph = 0; wet = 0; }
    inline double process (double x, double semis)
    {
        buf.push (x);
        const bool need = std::abs (semis) > 0.004;
        wet += ((need ? 1.0 : 0.0) - wet) * 0.0006;
        if (wet < 1e-4 && ! need) return x;
        const double ratio = std::pow (2.0, semis / 12.0);
        ph += (1.0 - ratio) / W; ph -= std::floor (ph);
        const double f0 = ph, f1 = std::fmod (ph + 0.5, 1.0);
        const double y = buf.read (2.0 + W * f0) * std::sin (kPi * f0) + buf.read (2.0 + W * f1) * std::sin (kPi * f1);
        return x * (1.0 - wet) + y * wet;
    }
private:
    double fs = 48000, W = 3600, ph = 0, wet = 0; Line buf;
};

//==============================================================================
// PAD: Kanal-Vocoder. Die gesungene Stimme formt (Silben, Vokale) eine weiche Synth-Fläche
// pro Akkordton; Zischlaute kommen über ein Rausch-Band dazu, damit die Aussprache erkennbar bleibt.
class PadVocoder
{
public:
    static constexpr int kBands = 18, kMaxV = 6;
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (int b = 0; b < kBands; ++b)
        {
            const double fc = 140.0 * std::pow (8500.0 / 140.0, (double) b / (kBands - 1));
            fcs[(size_t) b] = fc;
            for (int k = 0; k < 2; ++k) mod[(size_t) b][(size_t) k].bandPass (fs, fc, 5.0);
            for (int v = 0; v < kMaxV; ++v) for (int k = 0; k < 2; ++k) car[(size_t) v][(size_t) b][(size_t) k].bandPass (fs, fc, 5.0);
            for (int k = 0; k < 2; ++k) nz[(size_t) b][(size_t) k].bandPass (fs, fc, 5.0);
            // Bänder anheben, damit Saw x Stimme nicht dumpf wird (beide fallen nach oben ab)
            tilt[(size_t) b] = std::pow (fc / 700.0, 0.12) / (1.0 + std::pow (fc / 4500.0, 2.0));
        }
        atk = timeCoef (6.0, fs); rel = timeCoef (90.0, fs);
        reset();
    }
    void reset()
    {
        env.fill (0.0); ph = {};
        for (auto& a : car) for (auto& b : a) for (auto& c : b) c.reset();
        for (auto& a : mod) for (auto& c : a) c.reset();
        for (auto& a : nz) for (auto& c : a) c.reset();
    }
    // Modulator (die Lead-Stimme) einmal pro Sample analysieren
    void analyse (double x)
    {
        lev = 0;
        for (int b = 0; b < kBands; ++b)
        {
            const double y = mod[(size_t) b][1].process (mod[(size_t) b][0].process (x, 0), 0);
            const double a = std::abs (y) * 3.0;
            auto& e = env[(size_t) b];
            e += (a > e ? atk : rel) * (a - e);
            lev += e;
        }
        // Rausch-Träger für die Zischlaute (nur obere Bänder)
        const double n = rnd.next();
        hiss = 0;
        for (int b = 11; b < kBands; ++b)
            hiss += nz[(size_t) b][1].process (nz[(size_t) b][0].process (n, 0), 0) * env[(size_t) b] * tilt[(size_t) b];
        hiss *= 0.7;
    }
    // Eine Pad-Stimme auf Tonhöhe "midi" (darf gleiten)
    double voice (int v, double midi)
    {
        if (midi <= 0) return 0.0;
        auto& p = ph[(size_t) v];
        const double f0 = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
        static const double dc[3] = { 1.0, 1.0045, 0.9957 };
        double c = 0;
        for (int k = 0; k < 3; ++k)
        {
            const double dt = f0 * dc[k] / fs;
            double& q = p[(size_t) k];
            q += dt; if (q >= 1.0) q -= 1.0;
            c += saw (q, dt);
        }
        double& qs = p[3]; qs += 0.5 * f0 / fs; if (qs >= 1.0) qs -= 1.0;
        c = 0.33 * c + 0.1 * std::sin (2.0 * 3.141592653589793 * qs);   // Sub-Oktave für Wärme
        double y = 0;
        for (int b = 0; b < kBands; ++b)
            y += car[(size_t) v][(size_t) b][1].process (car[(size_t) v][(size_t) b][0].process (c, 0), 0) * env[(size_t) b] * tilt[(size_t) b];
        return y * 2.2;
    }
    double hissOut() const { return hiss; }
private:
    static inline double saw (double t, double dt)
    {
        double y = 2.0 * t - 1.0;
        if (t < dt) { const double x = t / dt; y -= x + x - x * x - 1.0; }
        else if (t > 1.0 - dt) { const double x = (t - 1.0) / dt; y -= x * x + x + x + 1.0; }
        return y;
    }
    double fs = 48000, atk = 0.01, rel = 0.001, lev = 0, hiss = 0;
    std::array<double, kBands> fcs {}, tilt {}, env {};
    std::array<std::array<Biquad, 2>, kBands> mod, nz;
    std::array<std::array<std::array<Biquad, 2>, kBands>, kMaxV> car;
    std::array<std::array<double, 4>, kMaxV> ph {};
    Noise rnd { 77 };
};
} // namespace km::cverb
