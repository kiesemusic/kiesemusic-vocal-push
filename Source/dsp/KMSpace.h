// KieseMusic Vocal Push – Raum: tempo-synchrones Delay, Reverb (FDN), Ducking
#pragma once
#include "KMDsp.h"

namespace km
{

//==============================================================================
// Ducking: drückt das Effektsignal runter, solange die Stimme selbst singt
class Ducker
{
public:
    void prepare (double fs) { att = timeCoef (5.0, fs); rel = timeCoef (300.0, fs); gSm = timeCoef (30.0, fs); env = 0; g = 0; }
    inline double gain (double vocalAbs, double amount)
    {
        env += (vocalAbs > env ? att : rel) * (vocalAbs - env);
        const double redDb = amount * 20.0 * clamp01 ((gainToDb (env) + 45.0) / 25.0);
        g += gSm * (redDb - g);
        return dbToGain (-g);
    }
    double reductionDb() const { return g; }
private:
    double att = 0, rel = 0, gSm = 0, env = 0, g = 0;
};

//==============================================================================
class TempoDelay
{
public:
    enum Type { Stereo = 0, PingPong, Wide, Dub, Tape, Slapback, NumTypes };
    // Notenwerte in Viertelnoten
    static constexpr int kNumDivs = 10;
    static double divisionQuarters (int i)
    {
        static const double q[kNumDivs] = { 4.0, 2.0, 3.0, 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0, 0.25 };
        return q[std::clamp (i, 0, kNumDivs - 1)];
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& l : line) l.prepare ((int) (6.5 * fs));
        timeC = timeCoef (60.0, fs);
        ducker.prepare (fs);
        configure (type);
        reset();
    }
    void reset()
    {
        for (auto& l : line) l.reset();
        for (auto* f : { &hpL, &hpR, &lpL, &lpR }) f->reset();
        fbL = fbR = 0; wowPh = 0; level = 0; curL = curR = -1;
    }

    void setType (int t)
    {
        t = std::clamp (t, 0, (int) NumTypes - 1);
        if (t != type) { type = t; configure (type); }
    }

    // in: Vocal (Stereo) -> addiert Delay-Signal in outL/outR
    inline void process (double inL, double inR, int numCh, double& outL, double& outR,
                         double bpm, int division, double feedback, double mix, double duck, double width = 1.0)
    {
        double secs = divisionQuarters (division) * 60.0 / std::clamp (bpm, 30.0, 300.0);
        if (type == Slapback) secs = 0.105;
        double tL = secs * fs, tR = tL;
        if (type == Wide) tR = tL + 0.018 * fs;
        if (curL < 0) { curL = tL; curR = tR; }
        curL += timeC * (tL - curL);
        curR += timeC * (tR - curR);

        double dL = curL, dR = curR;
        if (type == Tape)
        {
            wowPh += 0.5 / fs; wowPh -= std::floor (wowPh);
            const double w = 0.0005 * fs * std::sin (2 * kPi * wowPh);
            dL += w; dR += w;
        }

        const double fbGain = feedbackGain (type, feedback);
        const double mono = numCh > 1 ? 0.5 * (inL + inR) : inL;

        double xL, xR;
        if (type == PingPong) { xL = mono + fbR * fbGain; xR = fbL * fbGain; }
        else                  { xL = (numCh > 1 ? inL : mono) + fbL * fbGain; xR = (numCh > 1 ? inR : mono) + fbR * fbGain; }

        if (type == Slapback) { xL = xR = mono + 0.5 * (fbL + fbR) * fbGain; }

        line[0].push (xL); line[1].push (xR);
        double yL = line[0].read (dL), yR = line[1].read (dR);

        if (filtered)
        {
            yL = lpL.process (hpL.process (yL, 0), 0);
            yR = lpR.process (hpR.process (yR, 0), 0);
        }
        if (type == Dub || type == Tape) { yL = std::tanh (yL); yR = std::tanh (yR); }
        fbL = yL; fbR = yR;

        const double g = mix * ducker.gain (std::abs (mono), duck);
        const double mid = 0.5 * (yL + yR), side = 0.5 * (yL - yR) * width;   // Stereobreite des Delays
        if (numCh > 1) { outL += (mid + side) * g; outR += (mid - side) * g; }
        else outL += mid * g;
        level += 0.002 * (std::abs (yL + yR) * 0.5 * g - level);
    }

    double wetLevel() const { return level; }
    double duckDb() const { return ducker.reductionDb(); }
    double currentTimeSec() const { return curL / fs; }
    // für die Grafik: dieselben Rechenwege wie in process()
    static double feedbackGain (int t, double feedback) { return (t == Slapback) ? 0.3 * feedback : (t == Dub ? 1.05 : 0.9) * feedback; }
    static double delaySeconds (int t, int division, double bpm) { return t == Slapback ? 0.105 : divisionQuarters (division) * 60.0 / std::clamp (bpm, 30.0, 300.0); }

private:
    void configure (int t)
    {
        filtered = true;
        switch (t)
        {
            case Dub:  hpL.highPass (fs, 300); hpR.highPass (fs, 300); lpL.lowPass (fs, 2500); lpR.lowPass (fs, 2500); break;
            case Tape: hpL.highPass (fs, 120); hpR.highPass (fs, 120); lpL.lowPass (fs, 4000); lpR.lowPass (fs, 4000); break;
            case Wide: hpL.highPass (fs, 250); hpR.highPass (fs, 250); lpL.lowPass (fs, 9000); lpR.lowPass (fs, 9000); break;
            default:   hpL.highPass (fs, 150); hpR.highPass (fs, 150); lpL.lowPass (fs, 11000); lpR.lowPass (fs, 11000); break;
        }
    }

    double fs = 48000, timeC = 0, fbL = 0, fbR = 0, wowPh = 0, level = 0, curL = -1, curR = -1;
    int type = Stereo;
    bool filtered = true;
    std::array<DelayLine, 2> line;
    Biquad hpL, hpR, lpL, lpR;
    Ducker ducker;
};

//==============================================================================
// Reverb: 8-Kanal Feedback-Delay-Network mit Householder-Matrix,
// Eingangs-Diffusion, Dämpfung und leichter Modulation
class FdnReverb
{
public:
    enum Type { Hall = 0, Plate, Room, Chamber, Cathedral, NumTypes };
    static constexpr int N = 8;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& l : lines) l.prepare ((int) (0.075 * 1.7 * fs) + (int) (0.004 * fs) + 64);
        for (auto& a : ap) a.prepare ((int) (0.02 * fs));
        pre.prepare ((int) (0.06 * fs));
        inHP.highPass (fs, 200.0);
        ducker.prepare (fs);
        applied = -1.0;
        reset();
    }
    void reset()
    {
        for (auto& l : lines) l.reset();
        for (auto& a : ap) a.reset();
        pre.reset(); inHP.reset();
        damp.fill (0.0); modPh = 0; level = 0;
    }

    void configure (int t, double sizeKnob)
    {
        t = std::clamp (t, 0, (int) NumTypes - 1);
        if (t == type && std::abs (sizeKnob - applied) < 0.002) return;
        type = t; applied = sizeKnob;
        static const double size[] = { 1.0,  0.65, 0.45, 0.8,  1.6  };
        configureCustom (size[t], rt60For (t, sizeKnob), dampHzFor (t), preDelayMsFor (t), t == Plate ? 0.7 : 0.6, t == Room ? 0.6 : 1.0);
    }
    //                                   Hall  Plate Room  Chamber Cathedral
    static double rt60For (int t, double sizeKnob) { static const double rt[] = { 2.8, 1.8, 0.6, 1.4, 5.5 }; return rt[std::clamp (t, 0, 4)] * (0.35 + 1.3 * sizeKnob); }
    static double dampHzFor (int t)     { static const double d[] = { 5000, 9000, 6000, 7000, 4000 }; return d[std::clamp (t, 0, 4)]; }
    static double preDelayMsFor (int t) { static const double p[] = { 25, 0, 5, 12, 40 }; return p[std::clamp (t, 0, 4)]; }

    // Freie Konfiguration (z. B. für LOFI-Räume, Chor, Reverse Hall)
    void configureCustom (double sizeScale, double rt, double dampHz, double preMs, double diffusion = 0.6, double apScale = 1.0, double modMs = 0.3)
    {
        modDepthMs = modMs;
        static const double base[N] = { 29.7, 37.1, 41.1, 43.7, 53.0, 59.9, 67.7, 73.1 };
        sizeScale = std::min (sizeScale, 1.7);
        for (int i = 0; i < N; ++i)
        {
            len[(size_t) i] = base[i] * 0.001 * sizeScale * fs;
            fbG[(size_t) i] = std::pow (10.0, -3.0 * len[(size_t) i] / (std::max (0.05, rt) * fs));
        }
        dampC = 1.0 - std::exp (-2.0 * kPi * dampHz / fs);
        preSamples = std::clamp (preMs * 0.001 * fs, 1.0, 0.055 * fs);
        apG = diffusion;
        static const double apMs[4] = { 4.7, 3.6, 12.7, 9.3 };
        for (int i = 0; i < 4; ++i) apLen[(size_t) i] = apMs[i] * 0.001 * fs * apScale;
    }

    inline void process (double inL, double inR, int numCh, double& outL, double& outR, double mix, double duck)
    {
        const double mono = numCh > 1 ? 0.5 * (inL + inR) : inL;
        pre.push (inHP.process (mono, 0));
        double x = pre.read (preSamples);

        for (int i = 0; i < 4; ++i)        // Allpass-Diffusion
        {
            const double d = ap[(size_t) i].read (apLen[(size_t) i]);
            const double v = x + apG * d;
            ap[(size_t) i].push (v);
            x = d - apG * v;
        }

        modPh += 0.7 / fs; modPh -= std::floor (modPh);
        const double mod = modDepthMs * 0.001 * fs * std::sin (2 * kPi * modPh);

        std::array<double, N> y {};
        double sum = 0.0;
        for (int i = 0; i < N; ++i)
        {
            const double d = len[(size_t) i] + ((i == 1) ? mod : (i == 5 ? -mod : 0.0));
            double v = lines[(size_t) i].read (d);
            damp[(size_t) i] += dampC * (v - damp[(size_t) i]);
            y[(size_t) i] = damp[(size_t) i] * fbG[(size_t) i];
            sum += y[(size_t) i];
        }
        const double h = 2.0 / N * sum;
        for (int i = 0; i < N; ++i)
            lines[(size_t) i].push (y[(size_t) i] - h + x * 0.35);

        double l = 0, r = 0;
        for (int i = 0; i < N; ++i)
        {
            l += ((i & 1) ? -1.0 : 1.0) * y[(size_t) i];
            r += ((i & 2) ? -1.0 : 1.0) * y[(size_t) i];
        }
        const double g = mix * 0.5 * ducker.gain (std::abs (mono), duck);
        outL += l * g;
        if (numCh > 1) outR += r * g;
        level += 0.001 * (std::abs (l) * g - level);
    }

    double wetLevel() const { return level; }
    double duckDb() const { return ducker.reductionDb(); }

private:
    double fs = 48000, applied = -1, dampC = 0.5, preSamples = 1, apG = 0.6, modPh = 0, level = 0, modDepthMs = 0.3;
    int type = -1;
    std::array<DelayLine, N> lines;
    std::array<DelayLine, 4> ap;
    std::array<double, N> len {}, fbG {}, damp {};
    std::array<double, 4> apLen {};
    DelayLine pre;
    Biquad inHP;
    Ducker ducker;
};

} // namespace km
