// KieseMusic Vocal Mix Designer – MANUAL EQ
// 8 frei setzbare Bänder, Bedienung angelehnt an moderne Analyzer-EQs.
//
// Klang:
//  - Glocken ohne „Stauchung“ zu den Höhen hin: Entwurf nach Orfanidis (vorgegebene Verstärkung bei der Nyquist-Frequenz),
//    der Frequenzgang entspricht dem analogen Vorbild auch bei 10–20 kHz (normale Digital-EQs werden dort schmaler)
//  - Kuhschwanz-Filter mit Flankensteilheit (Q), Hoch-/Tiefpass 6–96 dB/Oktave (Butterworth, Resonanz über Q)
//  - Kerbfilter und Neigungsfilter (Tilt)
//  - Jedes Band optional dynamisch: hebt/senkt nur, wenn das Band über die Schwelle kommt (z. B. Härten nur wenn laut)
//  - Weiche Übergänge: Parameter gleiten, Koeffizienten werden alle 32 Samples nachgeführt (kein Zippern)
//  - Auto-Gain: hält die Lautheit gleich, damit man nicht „lauter = besser“ hört
// Echtzeit: keine Speicheranforderung, keine Sperren im Audio-Thread.
#pragma once
#include "KMDsp.h"
#include "KMEqLook.h"
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <algorithm>

namespace km
{
namespace eq
{
constexpr int kBands = 8;
enum Type { Bell = 0, LowShelf, HighShelf, LowCut, HighCut, Notch, Tilt, kTypes };
static const int kSlopes[] = { 6, 12, 18, 24, 36, 48, 72, 96 };   // dB/Oktave für Hoch-/Tiefpass
constexpr int kSlopeCount = 8;

struct BandParams
{
    bool on = false; int type = Bell; double freq = 1000, gainDb = 0, q = 0.71; int slope = 3;   // slope-Index (24 dB)
    double dynRange = 0, dynThr = -30;                 // dynamisch: 0 = aus; Bereich in dB (+/-), Schwelle dBFS
    int mode = 0;                                      // 0 statisch, 1 dynamisch, 2 spektral
};

// Biquad in transponierter Direktform II (double), Koeffizienten frei setzbar
struct Bq
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<double, 2> z1 {}, z2 {};
    inline double process (double x, int ch)
    {
        double& s1 = z1[(size_t) ch]; double& s2 = z2[(size_t) ch];
        const double y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = {}; z2 = {}; }
    void identity() { b0 = 1; b1 = b2 = a1 = a2 = 0; }
    std::complex<double> response (double w) const
    {
        const std::complex<double> z = std::polar (1.0, -w), z2c = z * z;
        return (b0 + b1 * z + b2 * z2c) / (1.0 + a1 * z + a2 * z2c);
    }
};

// ----- Entwürfe (w0 in rad/Sample) -----

// Glocke nach Orfanidis (1997), G0 = 1, GB = sqrt(G) (Bandbreite bei halber dB-Verstärkung)
inline void designBell (Bq& f, double fs, double freq, double gainDb, double q)
{
    if (std::abs (gainDb) < 0.01) { f.identity(); return; }
    const double w0 = 2.0 * kPi * std::clamp (freq, 10.0, 0.49 * fs) / fs;
    const double G = std::pow (10.0, gainDb / 20.0), G0 = 1.0, GB = std::sqrt (G);
    // analoge Bandbreite aus Q (Oktaven-Bandbreite um w0)
    const double bwOct = 2.0 / std::log (2.0) * std::asinh (1.0 / (2.0 * q));
    const double Dw = w0 * (std::pow (2.0, bwOct / 2.0) - std::pow (2.0, -bwOct / 2.0));
    const double G2 = G * G, GB2 = GB * GB, G02 = G0 * G0;
    const double F = std::abs (G2 - GB2), G00 = std::abs (G2 - G02), F00 = std::abs (GB2 - G02);
    const double pi2 = kPi * kPi, wd = (w0 * w0 - pi2);
    const double num = G02 * wd * wd + G2 * F00 * pi2 * Dw * Dw / F;
    const double den = wd * wd + F00 * pi2 * Dw * Dw / F;
    const double G1 = std::sqrt (num / den);
    const double G01 = std::abs (G2 - G0 * G1), G11 = std::abs (G2 - G1 * G1), F01 = std::abs (GB2 - G0 * G1), F11 = std::abs (GB2 - G1 * G1);
    const double t = std::tan (w0 / 2.0);
    const double W2 = std::sqrt (G11 / G00) * t * t;
    const double DW = (1.0 + std::sqrt (F00 / F11) * W2) * std::tan (std::min (Dw, 3.0) / 2.0);
    const double C = F11 * DW * DW - 2.0 * W2 * (F01 - std::sqrt (F00 * F11));
    const double D = 2.0 * W2 * (G01 - std::sqrt (G00 * G11));
    const double A = std::sqrt (std::max (0.0, (C + D) / F));
    const double B = std::sqrt (std::max (0.0, (G2 * C + GB2 * D) / F));
    const double n = 1.0 / (1.0 + W2 + A);
    f.b0 = (G1 + G0 * W2 + B) * n;
    f.b1 = -2.0 * (G1 - G0 * W2) * n;
    f.b2 = (G1 - B + G0 * W2) * n;
    f.a1 = -2.0 * (1.0 - W2) * n;
    f.a2 = (1.0 + W2 - A) * n;
    if (! (std::isfinite (f.b0) && std::isfinite (f.a1) && std::isfinite (f.a2))) f.identity();
}

// Kuhschwanz (RBJ) mit Steilheit über Q
inline void designShelf (Bq& f, double fs, double freq, double gainDb, double q, bool high)
{
    if (std::abs (gainDb) < 0.01) { f.identity(); return; }
    const double A = std::pow (10.0, gainDb / 40.0), w0 = 2.0 * kPi * std::clamp (freq, 10.0, 0.49 * fs) / fs;
    const double cw = std::cos (w0), al = std::sin (w0) / (2.0 * std::max (0.1, q)), sa = 2.0 * std::sqrt (A) * al;
    double b0, b1, b2, a0, a1, a2;
    if (! high)
    {
        b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sa);
        a0 = (A + 1) + (A - 1) * cw + sa; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sa;
    }
    else
    {
        b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sa);
        a0 = (A + 1) - (A - 1) * cw + sa; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sa;
    }
    f.b0 = b0 / a0; f.b1 = b1 / a0; f.b2 = b2 / a0; f.a1 = a1 / a0; f.a2 = a2 / a0;
}

inline void designPass (Bq& f, double fs, double freq, double q, bool high)
{
    const double w0 = 2.0 * kPi * std::clamp (freq, 10.0, 0.49 * fs) / fs, cw = std::cos (w0), al = std::sin (w0) / (2.0 * q), a0 = 1 + al;
    if (high) { f.b0 = (1 + cw) / 2 / a0; f.b1 = -(1 + cw) / a0; f.b2 = f.b0; }
    else      { f.b0 = (1 - cw) / 2 / a0; f.b1 = (1 - cw) / a0;  f.b2 = f.b0; }
    f.a1 = -2 * cw / a0; f.a2 = (1 - al) / a0;
}
inline void designPass1 (Bq& f, double fs, double freq, bool high)   // 1. Ordnung (6 dB/Okt.)
{
    const double k = std::tan (kPi * std::clamp (freq, 10.0, 0.49 * fs) / fs), n = 1.0 / (1.0 + k);
    if (high) { f.b0 = n; f.b1 = -n; } else { f.b0 = k * n; f.b1 = k * n; }
    f.b2 = 0; f.a1 = (k - 1.0) * n; f.a2 = 0;
}
inline void designNotch (Bq& f, double fs, double freq, double q)
{
    const double w0 = 2.0 * kPi * std::clamp (freq, 10.0, 0.49 * fs) / fs, cw = std::cos (w0), al = std::sin (w0) / (2.0 * q), a0 = 1 + al;
    f.b0 = 1 / a0; f.b1 = -2 * cw / a0; f.b2 = 1 / a0; f.a1 = -2 * cw / a0; f.a2 = (1 - al) / a0;
}

//==============================================================================
// Filterstufen eines Bandes entwerfen (Audio und Grafik benutzen genau dieselbe Rechnung)
//   g = wirksame Verstärkung in dB, fade = 0..1 (weiches Ein-/Ausblenden)
inline void designBand (const BandParams& p, double fs, double g, double fade, std::array<Bq, 8>& sec, int& nSec)
{
    nSec = 1;
    switch (p.type)
    {
        case Bell:      designBell (sec[0], fs, p.freq, g, p.q); break;
        case LowShelf:  designShelf (sec[0], fs, p.freq, g, p.q, false); break;
        case HighShelf: designShelf (sec[0], fs, p.freq, g, p.q, true); break;
        case Tilt:      // Neigung um die Mittenfrequenz: tiefer Kuhschwanz -g/2, hoher +g/2
            designShelf (sec[0], fs, p.freq, -0.5 * g, 0.55, false); designShelf (sec[1], fs, p.freq, 0.5 * g, 0.55, true); nSec = 2; break;
        case Notch:
            if (fade < 0.999) designBell (sec[0], fs, p.freq, -30.0 * fade, p.q); else designNotch (sec[0], fs, p.freq, p.q);
            break;
        case LowCut: case HighCut:
        {
            const bool hi = p.type == LowCut;                 // Low Cut = Hochpass
            const int order = kSlopes[std::clamp (p.slope, 0, kSlopeCount - 1)] / 6;
            const double fq = fade < 1.0 ? (hi ? std::exp (std::log (10.0) + (std::log (p.freq) - std::log (10.0)) * fade)
                                               : std::exp (std::log (0.49 * fs) + (std::log (p.freq) - std::log (0.49 * fs)) * fade)) : p.freq;
            int s = 0;
            if (order % 2) designPass1 (sec[(size_t) s++], fs, fq, hi);
            const int pairs = order / 2;
            for (int k = 0; k < pairs; ++k)
            {
                // Butterworth-Pole; die letzte Stufe bekommt die Resonanz aus Q
                const double th = kPi * (2.0 * k + 1.0) / (2.0 * order);
                double qq = 1.0 / (2.0 * std::sin (th));
                if (k == pairs - 1) qq *= std::max (0.3, p.q / 0.7071);
                designPass (sec[(size_t) s++], fs, fq, qq, hi);
            }
            nSec = std::max (1, s);
            break;
        }
        default: sec[0].identity();
    }
}

//==============================================================================
// Ein Band = bis zu 8 Biquads (96 dB/Okt.), Glätten, optional dynamisch
class Band
{
public:
    static constexpr int kMaxSec = 8;
    void prepare (double sampleRate) { fs = sampleRate; envC = std::exp (-1.0 / (0.010 * fs)); relC = std::exp (-1.0 / (0.120 * fs)); reset(); first = true; }
    void reset() { for (auto& s : sec) s.reset(); side.reset(); env = 0; }

    void setTarget (const BandParams& p) { tgt = p; }

    // alle 32 Samples: Parameter gleiten lassen und Koeffizienten setzen
    void update (double glide)
    {
        if (first) { cur = tgt; first = false; dirty = true; }
        auto mv = [&] (double& c, double t, bool logScale)
        {
            if (logScale) { const double lc = std::log (c), lt = std::log (t); const double nl = lt + (lc - lt) * glide; if (std::abs (nl - lc) > 1e-6) { c = std::exp (nl); dirty = true; } }
            else { const double n = t + (c - t) * glide; if (std::abs (n - c) > 1e-5) { c = n; dirty = true; } }
        };
        if (cur.type != tgt.type || cur.slope != tgt.slope || cur.on != tgt.on) { cur.type = tgt.type; cur.slope = tgt.slope; dirty = true; }
        onFade = tgt.on ? std::min (1.0, onFade + 0.08) : std::max (0.0, onFade - 0.08);   // weiches Ein/Aus
        cur.on = tgt.on || onFade > 0.0;
        mv (cur.freq, tgt.freq, true); mv (cur.gainDb, tgt.gainDb, false); mv (cur.q, tgt.q, true);
        cur.dynRange = tgt.dynRange; cur.dynThr = tgt.dynThr;
        // dynamisch: Zusatz-Verstärkung nach Pegel im Band
        double dyn = 0.0;
        if (std::abs (cur.dynRange) > 0.05 && hasGain (cur.type))
        {
            const double lvl = 10.0 * std::log10 (env + 1e-12);
            dyn = cur.dynRange * std::clamp ((lvl - cur.dynThr) / 12.0, 0.0, 1.0);
            if (std::abs (dyn - dynApplied) > 0.05) dirty = true;
        }
        if (std::abs (onFade - fadeApplied) > 1e-4) dirty = true;
        if (! dirty) return;
        dirty = false; dynApplied = dyn; fadeApplied = onFade;
        designBand (cur, fs, (cur.gainDb + dyn) * onFade, onFade, sec, nSec);
        if (! cur.on) { nSec = 1; sec[0].identity(); }
        // Seitenkette für dynamisch: Bandpass um die Bandfrequenz
        if (std::abs (cur.dynRange) > 0.05) designPassBP (fs, cur.freq, std::max (0.5, cur.q));
    }

    inline double process (double x, int ch)
    {
        if (! cur.on && onFade <= 0.0) return x;
        for (int i = 0; i < nSec; ++i) x = sec[(size_t) i].process (x, ch);
        return x;
    }
    inline void sidechain (double mono)
    {
        if (std::abs (tgt.dynRange) < 0.05) return;
        const double v = side.process (mono, 0), e = v * v;
        env = e > env ? envC * env + (1 - envC) * e : relC * env + (1 - relC) * e;
    }
    // Frequenzgang (für die Grafik, nur Nachrichten-Thread mit eigener Kopie)
    std::complex<double> response (double w) const
    {
        std::complex<double> h = 1.0;
        for (int i = 0; i < nSec; ++i) h *= sec[(size_t) i].response (w);
        return h;
    }
    double dynamicDb() const { return dynApplied; }
    static bool hasGain (int t) { return t == Bell || t == LowShelf || t == HighShelf || t == Tilt; }

private:
    void designPassBP (double sr, double f, double q)
    {
        const double w0 = 2.0 * kPi * std::clamp (f, 10.0, 0.49 * sr) / sr, al = std::sin (w0) / (2.0 * q), a0 = 1 + al;
        side.b0 = al / a0; side.b1 = 0; side.b2 = -al / a0; side.a1 = -2 * std::cos (w0) / a0; side.a2 = (1 - al) / a0;
    }
    double fs = 48000, envC = 0, relC = 0, env = 0, onFade = 0, fadeApplied = -1, dynApplied = 0;
    BandParams tgt, cur; bool first = true, dirty = true;
    std::array<Bq, kMaxSec> sec {}; int nSec = 1;
    Bq side;
};

//==============================================================================
// Ganzer EQ
class ManualEq
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        look.prepare (fs); lookOn = false;
        for (auto& b : bands) b.prepare (fs);
        glide = std::exp (-32.0 / (0.03 * fs));       // ~30 ms Gleiten
        agC = std::exp (-32.0 / (0.40 * fs));
        cnt = 0; agGain = 1.0;
    }
    void reset() { for (auto& b : bands) b.reset(); look.reset(); }

    void setBand (int i, const BandParams& p)
    {
        BandParams q = p; if (q.mode != 1) q.dynRange = 0.0;          // dynamisch nur im Modus DYNAMISCH
        bands[(size_t) i].setTarget (q);
        LookStage::SpecBand sb; sb.on = p.on && p.mode == 2 && (p.type == Bell || p.type == LowShelf || p.type == HighShelf || p.type == Notch);
        sb.type = p.type; sb.freq = p.freq; sb.q = p.q; sb.thrDb = p.dynThr; sb.rangeDb = p.dynRange;
        look.setSpectral (i, sb);
    }
    // RESONANZEN: mode 0 FEST, 1 DYNAMISCH, 2 FOLGEN; Stärke 0..1
    void setReso (bool onR, int mode, double strength) { look.setReso (onR, mode, strength); }
    void setFixed (int i, bool onF, double freq, double depthDb, double q) { LookStage::Fixed f; f.on = onF; f.freq = freq; f.depthDb = depthDb; f.q = q; look.setFixed (i, f); }
    // nach allen set...-Aufrufen eines Blocks: braucht der EQ gerade Vorschau (Latenz)?
    void endParams() { lookOn = on && look.needLook(); }
    int latency() const { return lookOn ? look.latencyIfNeeded() : 0; }
    int maxLatency() const { return look.latencyIfNeeded(); }
    LookStage look;
    void setGlobal (bool enabled, bool autoGainOn, double outDb) { on = enabled; autoGain = autoGainOn; outGain = std::pow (10.0, outDb / 20.0); }
    void setSolo (int band) { solo = band; }     // -1 = aus; sonst nur dieses Band hören (Bandpass)

    bool active() const { return on || onMix > 0.0; }

    // Ein Stereo-Sample (l, r), in place
    inline void process (double& l, double& r, int numCh)
    {
        if (cnt-- <= 0) { cnt = 31; tick(); }
        const double target = on ? 1.0 : 0.0;
        onMix += (target - onMix) * 0.002;
        if (onMix < 1.0e-4 && ! on) { onMix = 0.0; return; }
        const double dl = l, dr = r;
        const double mono = 0.5 * (l + (numCh > 1 ? r : l));
        for (auto& b : bands) b.sidechain (mono);
        double yl = l, yr = r;
        for (auto& b : bands) { yl = b.process (yl, 0); if (numCh > 1) yr = b.process (yr, 1); }
        if (solo >= 0 && solo < kBands)
        {
            const double sl = soloF.process (dl, 0), sr = numCh > 1 ? soloF.process (dr, 1) : sl;
            yl = sl; yr = sr;
        }
        // Spektral-Bänder und Resonanzen (mit Vorschau, wenn nötig)
        look.process (yl, yr, numCh, lookOn);
        // Lautheit messen (für Auto-Gain), vorher/nachher
        pIn  += 0.0005 * (dl * dl - pIn);
        pOut += 0.0005 * (yl * yl - pOut);
        const double g = outGain * (autoGain && solo < 0 ? agGain : 1.0);
        yl *= g; yr *= g;
        l = dl + (yl - dl) * onMix;
        r = numCh > 1 ? dr + (yr - dr) * onMix : l;
    }

    // Kopien der aktuellen Filter für die Grafik
    const Band& band (int i) const { return bands[(size_t) i]; }

private:
    void tick()
    {
        for (auto& b : bands) b.update (glide);
        if (solo != soloApplied || solo >= 0)
        {
            soloApplied = solo;
            if (solo >= 0) { const auto& p = soloParams(); designSoloBP (p); }
        }
        // Auto-Gain: Pegel vor/nach angleichen, nur wenn Signal da ist
        if (pIn > 1.0e-7 && pOut > 1.0e-9)
        {
            const double want = std::clamp (std::sqrt (pIn / pOut), 0.25, 4.0);
            agGain = agC * agGain + (1 - agC) * want;
        }
    }
    const BandParams& soloParams() const { return soloP; }
    void designSoloBP (const BandParams&)
    {
        const double f = soloFreq.load(), q = std::max (0.4, soloQ.load());
        const double w0 = 2.0 * kPi * std::clamp (f, 10.0, 0.49 * fs) / fs, al = std::sin (w0) / (2.0 * q), a0 = 1 + al;
        soloF.b0 = al / a0; soloF.b1 = 0; soloF.b2 = -al / a0; soloF.a1 = -2 * std::cos (w0) / a0; soloF.a2 = (1 - al) / a0;
    }
public:
    std::atomic<double> soloFreq { 1000.0 }, soloQ { 1.0 };
private:
    double fs = 48000, glide = 0, agC = 0, agGain = 1, outGain = 1, onMix = 0, pIn = 0, pOut = 0;
    bool on = false, autoGain = false, lookOn = false;
    int cnt = 0, solo = -1, soloApplied = -2;
    BandParams soloP;
    Bq soloF;
    std::array<Band, kBands> bands;
};

} // namespace eq
} // namespace km
