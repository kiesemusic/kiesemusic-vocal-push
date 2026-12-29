// KieseMusic Vocal Push – Klangfarbe: TONE, BODY, Sättigung, LOFI, Doubler
#pragma once
#include "KMSpace.h"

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
    // body: -1..+1   (+: Fülle/Wärme bei 120 Hz,  -: Boxiness/Dröhnen entfernen)
    void prepare (double sampleRate) { fs = sampleRate; applied = 99; update (0.0); shelf.reset(); box.reset(); }
    void update (double body)
    {
        if (std::abs (body - applied) < 0.0005) return;
        applied = body;
        if (body >= 0.0) { shelf.lowShelf (fs, 110.0, 13.0 * body); box.peak (fs, 190.0, 0.9, 3.5 * body); }   // kräftiger: mehr Fundament + Wärme
        else             { shelf.lowShelf (fs, 100.0, 4.0 * body); box.peak (fs, 260.0, 1.1, 8.0 * body); }
    }
    inline double process (double x, int ch)
    {
        if (std::abs (applied) < 0.0005) return x;
        return box.process (shelf.process (x, ch), ch);
    }
private:
    double fs = 48000, applied = 99;
    Biquad shelf, box;
};

//==============================================================================
// Sättigung mit 5 Algorithmen und automatischem Pegelausgleich
//   POP EDGE: moderne Pop-Schärfe – nur der Präsenz-/Höhenbereich wird angezerrt
class Saturator
{
public:
    enum Type { Tape = 0, Tube, Console, Crunch, PopEdge, NumTypes };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& a : agc) a.prepare (fs);
        dc.highPass (fs, 15.0);
        tapeLP.lowPass (fs, 12000.0);
        edgeHP1.highPass (fs, 2800.0); edgeHP2.highPass (fs, 4500.0);
        edgeAir.highShelf (fs, 9000.0, 2.0);
        reset();
    }
    void reset() { for (auto& a : agc) a.reset(); dc.reset(); tapeLP.reset(); edgeHP1.reset(); edgeHP2.reset(); edgeAir.reset(); drive = 0.0; }

    static double shape (int type, double x)
    {
        switch (type)
        {
            case Tape:    return std::tanh (x);
            case Tube:    return x >= 0.0 ? 1.0 - std::exp (-x) : -(1.0 - std::exp (1.2 * x)) / 1.2;
            case Console: { const double y = std::clamp (x * 0.75, -1.0, 1.0); return 1.5 * (y - y * y * y / 3.0); }
            case Crunch:  return x / std::pow (1.0 + std::pow (std::abs (x), 6.0), 1.0 / 6.0);
            default:      return std::tanh (x);
        }
    }

    inline double process (double x, int ch, int type, double amount)
    {
        if (amount <= 0.0005) return x;
        double y;
        if (type == PopEdge)
        {
            const double hi = edgeHP1.process (x, ch);
            const double g = dbToGain (6.0 + 24.0 * amount);
            double h = std::tanh (hi * g + 0.15) - std::tanh (0.15);       // asymmetrisch -> dichte Obertöne
            h = edgeHP2.process (h, ch) / std::sqrt (g);
            y = edgeAir.process (x + h * (0.6 + 1.4 * amount), ch);
            y = std::tanh (y * 1.05) / std::tanh (1.05);
        }
        else
        {
            static const double maxDriveDb[] = { 24.0, 24.0, 18.0, 30.0 };
            const double g = dbToGain (maxDriveDb[type] * amount);
            y = shape (type, x * g);
            if (type == Tape) y = tapeLP.process (y, ch);
        }
        y = dc.process (y, ch);
        y *= agc[(size_t) ch].gain (x, y);
        if (ch == 0) drive += 0.001 * (std::abs (y - x) - drive);
        const double blend = std::min (1.0, amount * 4.0);
        return x + blend * (y - x);
    }
    double activity() const { return drive; }
    // Kennlinie für die Grafik (Eingang -1..1 -> Ausgang), gleiche Rechnung wie process(), Pegel wie nach dem Auto-Gain
    static double curve (int type, double x, double amount)
    {
        if (amount <= 0.0005) return x;
        double y;
        if (type == PopEdge) y = std::tanh (x * 1.05) / std::tanh (1.05);
        else
        {
            static const double maxDriveDb[] = { 24.0, 24.0, 18.0, 30.0 };
            const double g = dbToGain (maxDriveDb[std::clamp (type, 0, 3)] * amount);
            y = shape (type, x * g) / std::max (1.0e-6, std::abs (shape (type, g)));
        }
        const double blend = std::min (1.0, amount * 4.0);
        return x + blend * (y - x);
    }

private:
    double fs = 48000, drive = 0;
    std::array<AutoGain, 2> agc;
    Biquad dc, tapeLP, edgeHP1, edgeHP2, edgeAir;
};

//==============================================================================
// LOFI: 5 Algorithmen, AMOUNT regelt die Intensität, klickfreies Umschalten
//   PHONE · RADIO · DISTANT VOID · COMMS (Funk mit Squelch am Phrasenende)
class Lofi
{
public:
    enum Type { Off = 0, Phone, Radio, Void, Comms, NumTypes };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& w : wowLine) w.prepare ((int) (0.02 * fs));
        for (auto& a : agc) a.prepare (fs);
        room.prepare (fs);
        fadeStep = 1.0 / (0.012 * fs);
        envAtt = timeCoef (3.0, fs); envRel = timeCoef (60.0, fs);
        configure (active);
        reset();
    }

    void reset()
    {
        for (auto* f : { &hp1, &hp2, &lp1, &lp2, &pk, &nHP, &nLP }) f->reset();
        for (auto& w : wowLine) w.reset();
        for (auto& a : agc) a.reset();
        room.reset();
        phase1 = phase2 = 0.0; env = 0; activeTime = 0; squelch = 0; voiced = false;
    }

    void setType (int t) { pending = std::clamp (t, 0, (int) NumTypes - 1); }
    double level() const { return meter; }

    inline void process (double& l, double& r, int numCh, double amount)
    {
        if (pending != active)
        {
            fade -= fadeStep;
            if (fade <= 0.0) { fade = 0.0; active = pending; configure (active); reset(); }
        }
        else if (fade < 1.0) fade = std::min (1.0, fade + fadeStep);

        if (active == Off) { meter *= 0.999; return; }

        const double dl = l, dr = r;
        const double m = numCh > 1 ? 0.5 * (l + r) : l;
        double wl = algo (l, 0, amount), wr = numCh > 1 ? algo (r, 1, amount) : wl;

        wl *= agc[0].gain (dl, wl);
        if (numCh > 1) wr *= agc[1].gain (dr, wr);

        if (active == Void)
        {
            double rl = 0, rr = 0;
            room.process (wl, wr, numCh, rl, rr, 1.0, 0.0);
            const double wet = 1.2 + 0.8 * amount;
            wl = wl * 0.55 + rl * wet; wr = wr * 0.55 + rr * wet;
        }
        if (active == Comms) addSquelch (m, wl, wr, amount);

        const double wet = fade * amount;                 // 0 % = Originalsignal, steigt mit AMOUNT
        l = dl + wet * (wl - dl);
        if (numCh > 1) r = dr + wet * (wr - dr);
        meter += 0.002 * (std::abs (wl) * fade - meter);
    }

private:
public:
    // Filter je Typ (eine Stelle für Klang und Grafik)
    static void setupBand (int t, double fs, Biquad& hp1, Biquad& hp2, Biquad& lp1, Biquad& lp2, Biquad& pk)
    {
        switch (t)
        {
            case Phone:   hp1.highPass (fs, 450); hp2.highPass (fs, 450); lp1.lowPass (fs, 3000); lp2.lowPass (fs, 3000); pk.peak (fs, 1500, 1.0, 2.0); break;
            case Radio:   hp1.highPass (fs, 300); hp2.highPass (fs, 300); lp1.lowPass (fs, 4500); lp2.lowPass (fs, 5000); pk.peak (fs, 1500, 1.2, 6.0); break;
            case Void:    hp1.highPass (fs, 500); hp2.highPass (fs, 500); lp1.lowPass (fs, 2200); lp2.lowPass (fs, 2400); pk.peak (fs, 1000, 0.8, 2.0); break;
            case Comms:   hp1.highPass (fs, 650, 1.0); hp2.highPass (fs, 650); lp1.lowPass (fs, 2600, 1.0); lp2.lowPass (fs, 2600); pk.peak (fs, 1800, 1.4, 6.0); break;
            default: break;
        }
    }
    // Frequenzgang des LOFI-Bandfilters (für die Grafik)
    static std::complex<double> bandResponse (int t, double f, double fs = 48000.0)
    {
        Biquad a, b, c, d, e; setupBand (t, fs, a, b, c, d, e);
        return a.response (f, fs) * b.response (f, fs) * c.response (f, fs) * d.response (f, fs) * e.response (f, fs);
    }
private:
    void configure (int t)
    {
        setupBand (t, fs, hp1, hp2, lp1, lp2, pk);
        if (t == Void)  room.configureCustom (1.6, 4.5, 2200.0, 40.0, 0.7);
        if (t == Comms) { nHP.highPass (fs, 900); nLP.lowPass (fs, 3500); }
    }

    inline double band (double x, int ch) { return pk.process (lp2.process (lp1.process (hp2.process (hp1.process (x, ch), ch), ch), ch), ch); }

    inline double algo (double x, int ch, double a)
    {
        switch (active)
        {
            case Phone:   return std::tanh (band (x, ch) * (1.0 + 4.0 * a));
            case Radio:   return std::tanh (band (x, ch) * (1.0 + 3.0 * a));
            case Void:    return std::tanh (band (x, ch) * (1.0 + 1.5 * a));
            case Comms:   return Saturator::shape (Saturator::Crunch, band (x, ch) * (3.0 + 10.0 * a)) * 0.7;
            default:      return x;
        }
    }

    // Funk-Squelch: kurzes gefiltertes Rauschen, wenn eine Phrase endet
    inline void addSquelch (double m, double& wl, double& wr, double a)
    {
        const double s = std::abs (m);
        env += (s > env ? envAtt : envRel) * (s - env);
        const double lv = gainToDb (env);
        if (! voiced && lv > -38.0) { voiced = true; activeTime = 0; }
        if (voiced)
        {
            activeTime += 1.0 / fs;
            if (lv < -46.0) { voiced = false; if (activeTime > 0.15) squelch = 1.0; }
        }
        if (! voiced && lv < -50.0) { wl *= 0.0; wr *= 0.0; }          // Gate zwischen den Phrasen
        if (squelch > 0.0005)
        {
            const double n = nLP.process (nHP.process (noise.next(), 0), 0) * squelch * (0.25 + 0.25 * a);
            wl += n; wr += n;
            squelch *= std::exp (-1.0 / (0.03 * fs));
        }
    }

    double fs = 48000, fade = 1.0, fadeStep = 0.001, meter = 0;
    int active = Off, pending = Off;
    Biquad hp1, hp2, lp1, lp2, pk, nHP, nLP;
    std::array<DelayLine, 2> wowLine;
    std::array<AutoGain, 2> agc;
    FdnReverb room;
    Noise noise { 1234567u };
    double phase1 = 0, phase2 = 0, env = 0, envAtt = 0, envRel = 0, activeTime = 0, squelch = 0;
    bool voiced = false;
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
