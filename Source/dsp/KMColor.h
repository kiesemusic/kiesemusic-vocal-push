// KieseMusic Vocal Push – Klangfarbe: TONE, BODY, Sättigung, 6 LOFI-Algorithmen, Doubler
#pragma once
#include "KMDsp.h"

namespace km
{

//==============================================================================
// TONE: ein Regler morpht durch fünf abgestimmte Klangcharaktere
//   -100 WARM/DARK · -50 SMOOTH · 0 NEUTRAL · +50 PRESENCE · +100 AIR
class ToneShaper
{
public:
    void prepare (double sampleRate) { fs = sampleRate; applied = 99.0; update (0.0); reset(); }
    void reset() { for (auto& f : f4) f.reset(); }

    void update (double tone)   // -1 .. +1
    {
        if (std::abs (tone - applied) < 0.002) return;
        applied = tone;
        //                      300 Hz  1,2 kHz  3 kHz  Air-Shelf 10 kHz
        static const double A[5][4] = { {  3.0,  1.0, -4.5, -6.0 },     // WARM/DARK
                                        {  1.5,  0.0, -3.5, -1.0 },     // SMOOTH (Härte raus)
                                        {  0.0,  0.0,  0.0,  0.0 },     // NEUTRAL
                                        { -2.5,  1.5,  3.5,  1.0 },     // PRESENCE (nach vorne)
                                        { -3.0, -1.0,  2.0,  6.0 } };   // AIR (Glanz)
        const double pos = (std::clamp (tone, -1.0, 1.0) + 1.0) * 2.0;  // 0..4
        const int i = std::min (3, (int) pos);
        const double t = pos - i;
        double g[4];
        for (int k = 0; k < 4; ++k) g[k] = lerp (A[i][k], A[i + 1][k], t);
        f4[0].peak (fs, 300.0, 0.9, g[0]);
        f4[1].peak (fs, 1200.0, 0.8, g[1]);
        f4[2].peak (fs, 3000.0, 1.0, g[2]);
        f4[3].highShelf (fs, 10000.0, g[3]);
        isFlat = std::abs (tone) < 0.002;
    }

    inline double process (double x, int ch)
    {
        if (isFlat) return x;
        for (auto& f : f4) x = f.process (x, ch);
        return x;
    }

private:
    double fs = 48000, applied = 99.0;
    bool isFlat = true;
    std::array<Biquad, 4> f4;
};

//==============================================================================
class BodyShelf
{
public:
    void prepare (double sampleRate) { fs = sampleRate; applied = -1; update (0.0); shelf.reset(); }
    void update (double body)
    {
        if (std::abs (body - applied) < 0.0005) return;
        shelf.lowShelf (fs, 120.0, 9.0 * body);
        applied = body;
    }
    inline double process (double x, int ch) { return applied > 0.0005 ? shelf.process (x, ch) : x; }
private:
    double fs = 48000, applied = -1;
    Biquad shelf;
};

//==============================================================================
// Sättigung / Distortion mit 5 Algorithmen und automatischem Pegelausgleich
class Saturator
{
public:
    enum Type { Tape = 0, Tube, Console, Crunch, Fuzz, NumTypes };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& a : agc) a.prepare (fs);
        dc.highPass (fs, 15.0);
        tapeLP.lowPass (fs, 12000.0);
        fuzzLP.lowPass (fs, 7000.0);
        reset();
    }
    void reset() { for (auto& a : agc) a.reset(); dc.reset(); tapeLP.reset(); fuzzLP.reset(); drive = 0.0; }

    static double shape (int type, double x)
    {
        switch (type)
        {
            case Tape:    return std::tanh (x);
            case Tube:    return x >= 0.0 ? 1.0 - std::exp (-x) : -(1.0 - std::exp (1.2 * x)) / 1.2;
            case Console: { const double y = std::clamp (x * 0.75, -1.0, 1.0); return 1.5 * (y - y * y * y / 3.0); }
            case Crunch:  return x / std::pow (1.0 + std::pow (std::abs (x), 6.0), 1.0 / 6.0);
            case Fuzz:    { const double y = x + 0.25; return (y >= 0 ? 1.0 : -1.0) * (1.0 - std::exp (-3.0 * std::abs (y))); }
            default:      return x;
        }
    }

    inline double process (double x, int ch, int type, double amount)
    {
        if (amount <= 0.0005) return x;
        static const double maxDriveDb[NumTypes] = { 24.0, 24.0, 18.0, 30.0, 40.0 };
        const double g = dbToGain (maxDriveDb[type] * amount);
        double y = shape (type, x * g);
        if (type == Tape) y = tapeLP.process (y, ch);
        if (type == Fuzz) y = fuzzLP.process (y, ch);
        y = dc.process (y, ch);
        y *= agc[(size_t) ch].gain (x, y);
        if (ch == 0) drive += 0.001 * (std::abs (y - x) - drive);
        const double blend = std::min (1.0, amount * 4.0);
        return x + blend * (y - x);
    }
    double activity() const { return drive; }

private:
    double fs = 48000, drive = 0;
    std::array<AutoGain, 2> agc;
    Biquad dc, tapeLP, fuzzLP;
};

//==============================================================================
// LOFI: 6 Algorithmen, AMOUNT regelt die Intensität, klickfreies Umschalten
class Lofi
{
public:
    enum Type { Off = 0, Phone, Radio, Megaphone, Vintage, Bitcrush, Destroy, NumTypes };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        wow.prepare ((int) (0.02 * fs));
        for (auto& w : wowLine) w.prepare ((int) (0.02 * fs));
        for (auto& a : agc) a.prepare (fs);
        fadeStep = 1.0 / (0.012 * fs);
        configure (active);
        reset();
    }

    void reset()
    {
        for (auto* f : { &hp1, &hp2, &lp1, &lp2, &pk }) f->reset();
        for (auto& w : wowLine) w.reset();
        for (auto& a : agc) a.reset();
        holdL = holdR = 0.0; holdCount = 0.0; phase1 = phase2 = 0.0;
    }

    void setType (int t) { pending = std::clamp (t, 0, (int) NumTypes - 1); }
    int  activeType() const { return active; }
    double level() const { return meter; }

    // Stereo in place
    inline void process (double& l, double& r, int numCh, double amount)
    {
        // Umschalten: ausblenden -> wechseln -> einblenden
        if (pending != active)
        {
            fade -= fadeStep;
            if (fade <= 0.0) { fade = 0.0; active = pending; configure (active); reset(); }
        }
        else if (fade < 1.0) fade = std::min (1.0, fade + fadeStep);

        if (active == Off) { meter *= 0.999; return; }

        const double dl = l, dr = r;
        double wl = algo (l, 0, amount), wr = numCh > 1 ? algo (r, 1, amount) : wl;
        if (active == Bitcrush || active == Destroy) crushAdvance (amount);

        wl *= agc[0].gain (dl, wl);
        if (numCh > 1) wr *= agc[1].gain (dr, wr);

        const double wet = fade * (0.5 + 0.5 * amount);
        l = dl + wet * (wl - dl);
        if (numCh > 1) r = dr + wet * (wr - dr);
        meter += 0.002 * (std::abs (wl) * fade - meter);
    }

private:
    void configure (int t)
    {
        switch (t)
        {
            case Phone:     hp1.highPass (fs, 450); hp2.highPass (fs, 450); lp1.lowPass (fs, 3000); lp2.lowPass (fs, 3000); pk.peak (fs, 1500, 1.0, 2.0); break;
            case Radio:     hp1.highPass (fs, 300); hp2.highPass (fs, 300); lp1.lowPass (fs, 4500); lp2.lowPass (fs, 5000); pk.peak (fs, 1500, 1.2, 6.0); break;
            case Megaphone: hp1.highPass (fs, 700, 1.0); hp2.highPass (fs, 700); lp1.lowPass (fs, 2600, 1.0); lp2.lowPass (fs, 2600); pk.peak (fs, 1800, 2.0, 9.0); break;
            case Vintage:   hp1.highPass (fs, 120); hp2.highPass (fs, 120); lp1.lowPass (fs, 5500); lp2.lowPass (fs, 5500); pk.peak (fs, 800, 0.7, 2.0); break;
            case Bitcrush:  hp1.highPass (fs, 80);  hp2.highPass (fs, 80);  lp1.lowPass (fs, 12000); lp2.lowPass (fs, 12000); pk.peak (fs, 2000, 1.0, 0.0); break;
            case Destroy:   hp1.highPass (fs, 500); hp2.highPass (fs, 500); lp1.lowPass (fs, 3500); lp2.lowPass (fs, 3500); pk.peak (fs, 1200, 1.5, 5.0); break;
            default: break;
        }
    }

    inline double band (double x, int ch) { return pk.process (lp2.process (lp1.process (hp2.process (hp1.process (x, ch), ch), ch), ch), ch); }

    inline double algo (double x, int ch, double a)
    {
        switch (active)
        {
            case Phone:     return std::tanh (band (x, ch) * (1.0 + 4.0 * a));
            case Radio:     return std::tanh (band (x, ch) * (1.0 + 3.0 * a));
            case Megaphone: return Saturator::shape (Saturator::Crunch, band (x, ch) * (2.0 + 10.0 * a));
            case Vintage:
            {
                if (ch == 0) { phase1 += 0.4 / fs; phase2 += 6.0 / fs; phase1 -= std::floor (phase1); phase2 -= std::floor (phase2); }
                const double d = (0.004 + 0.0006 * a * std::sin (2 * kPi * phase1) + 0.00008 * std::sin (2 * kPi * phase2)) * fs;
                wowLine[(size_t) ch].push (x);
                return std::tanh (band (wowLine[(size_t) ch].read (d), ch) * (1.0 + 2.0 * a));
            }
            case Bitcrush:
            {
                double& h = (ch == 0) ? holdL : holdR;
                if (holdCount <= 0.0) h = quantize (x, 12.0 - 7.0 * a);
                return band (h, ch);
            }
            case Destroy:
            {
                double& h = (ch == 0) ? holdL : holdR;
                const double y = Saturator::shape (Saturator::Fuzz, band (x, ch) * (4.0 + 20.0 * a)) * 0.6;
                if (holdCount <= 0.0) h = quantize (y, 9.0);
                return h;
            }
            default: return x;
        }
    }

    inline void crushAdvance (double a)
    {
        const double targetRate = (active == Bitcrush) ? (16000.0 - 10000.0 * a) : 11025.0;
        if (holdCount <= 0.0) holdCount += fs / targetRate;
        holdCount -= 1.0;
    }

    static double quantize (double x, double bits)
    {
        const double steps = std::pow (2.0, bits - 1.0);
        return std::round (x * steps) / steps;
    }

    double fs = 48000, fade = 1.0, fadeStep = 0.001, meter = 0;
    int active = Off, pending = Off;
    Biquad hp1, hp2, lp1, lp2, pk;
    DelayLine wow;
    std::array<DelayLine, 2> wowLine;
    std::array<AutoGain, 2> agc;
    double holdL = 0, holdR = 0, holdCount = 0, phase1 = 0, phase2 = 0;
};

//==============================================================================
// Doubler / Widener: zwei leicht modulierte, kurz verzögerte Stimmen links/rechts
class Doubler
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& d : line) d.prepare ((int) (0.03 * fs));
        hp.highPass (fs, 200.0);
        reset();
    }
    void reset() { for (auto& d : line) d.reset(); hp.reset(); p1 = 0; p2 = 0.37; }

    inline void process (double& l, double& r, int numCh, double width)
    {
        const double m = numCh > 1 ? 0.5 * (l + r) : l;
        const double s = hp.process (m, 0);
        line[0].push (s); line[1].push (s);
        if (width <= 0.0005) return;

        p1 += 0.27 / fs; p2 += 0.41 / fs; p1 -= std::floor (p1); p2 -= std::floor (p2);
        const double vA = line[0].read ((0.012 + 0.0015 * std::sin (2 * kPi * p1)) * fs);
        const double vB = line[1].read ((0.019 + 0.0020 * std::sin (2 * kPi * p2)) * fs);
        if (numCh > 1)
        {
            l += width * (0.6 * vA - 0.15 * vB);
            r += width * (0.6 * vB - 0.15 * vA);
        }
        else l += width * 0.4 * (vA + vB);
    }

private:
    double fs = 48000, p1 = 0, p2 = 0;
    std::array<DelayLine, 2> line;
    Biquad hp;
};

} // namespace km
