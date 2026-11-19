// KieseMusic Vocal Push – CREATIVE: ergänzende Layer-Effekte (Basis-Samplerate, keine Zusatzlatenz)
//
//   WARM OCTAVE     – natürliche, warme Unteroktave wie ein eingesungener Layer (PSOLA, Formanten
//                     leicht tiefer, weiche Grain-Übergänge, Humanisierung), breit, HP 120 / LP 2,6k
//   DOUBLE TRACKS   – 3 realistische Dopplungen (eigenes Timing, Mikro-Tonhöhe, Timbre)
//   KINDERCHOR      – 6 Stimmen +12, enges Timing, unterschiedliche Stimmfarben, eigenes Vibrato
//   WHISPER DOUBLE  – gehauchte, hochgefilterte Kopie der Stimme, breit
//   HUM PAD         – gesummter Pad, der der Melodie folgt
//   STADIUM CHANT   – 16 Stimmen, humanisiert, großer Raum
//   INFINITE PAD    – die ganze Stimme in einem sehr langen, schwebenden Hall
//   SHIMMER REVERB  – Hall, der beim Ausklingen eine Oktave nach oben steigt
//   REVERSE DELAY   – rückwärts laufende Echos nach dem Wort (1/2, 1/4, 1/8)
#pragma once
#include "KMSpace.h"
#include <memory>

namespace km
{

//==============================================================================
class History
{
public:
    void prepare (int minSize) { int s = 1; while (s < minSize) s <<= 1; buf.assign ((size_t) s, 0.0f); mask = s - 1; n = 0; }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); n = 0; }
    inline void push (double x) { buf[(size_t) (n & mask)] = (float) x; ++n; }
    long long now() const { return n; }
    inline double at (double pos) const
    {
        pos = std::clamp (pos, (double) (n - mask + 3), (double) (n - 3));
        const long long i = (long long) std::floor (pos);
        const double f = pos - (double) i;
        const double y0 = g (i - 1), y1 = g (i), y2 = g (i + 1), y3 = g (i + 2);
        const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
private:
    inline double g (long long i) const { return buf[(size_t) (i & mask)]; }
    std::vector<float> buf;
    long long mask = 0, n = 0;
};

//==============================================================================
// Tonhöhenerkennung (YIN) auf 2x dezimiertem Signal
class PitchTracker
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate; dfs = fs / 2.0;
        aa.lowPass (fs, std::min (5000.0, 0.2 * fs));
        W = 1024; while (W < (int) (dfs / 60.0) * 2 + 64) W <<= 1;
        ring.assign ((size_t) W, 0.0f); frame.assign ((size_t) W, 0.0f);
        tauMax = (int) (dfs / 65.0); tauMin = std::max (2, (int) (dfs / 1000.0));
        d.assign ((size_t) tauMax + 2, 0.0);
        hop = std::max (64, (int) (dfs / 150.0));
        reset();
    }
    void reset() { std::fill (ring.begin(), ring.end(), 0.0f); w = 0; hc = 0; dec = false; f0 = 0; conf = 0; voiced = false; aa.reset(); }

    inline void push (double x)
    {
        const double y = aa.process (x, 0);
        dec = ! dec;
        if (! dec) return;
        ring[(size_t) w] = (float) y; w = (w + 1) % W;
        if (++hc >= hop) { hc = 0; analyse(); }
    }

    double f0 = 0, conf = 0;
    bool voiced = false;

private:
    void analyse()
    {
        double e = 0;
        for (int i = 0; i < W; ++i) { frame[(size_t) i] = ring[(size_t) ((w + i) % W)]; e += frame[(size_t) i] * (double) frame[(size_t) i]; }
        if (std::sqrt (e / W) < 0.003) { voiced = false; conf = 0; return; }
        const int len = W - tauMax - 1, base = 0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double s = 0; const float* a = frame.data() + base; const float* b = frame.data() + base + tau;
            for (int j = 0; j < len; ++j) { const double df = (double) a[j] - b[j]; s += df * df; }
            d[(size_t) tau] = s;
        }
        double run = 0; d[0] = 1.0;
        for (int tau = 1; tau <= tauMax; ++tau) { run += d[(size_t) tau]; d[(size_t) tau] = run > 0 ? d[(size_t) tau] * tau / run : 1.0; }
        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (d[(size_t) tau] < 0.15) { while (tau + 1 < tauMax && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau; best = tau; break; }
        if (best < 0)
        {
            best = tauMin;
            for (int tau = tauMin; tau < tauMax; ++tau) if (d[(size_t) tau] < d[(size_t) best]) best = tau;
            if (d[(size_t) best] > 0.35) { voiced = false; conf = 1.0 - d[(size_t) best]; return; }
        }
        double tauF = best;
        if (best > 1 && best < tauMax)
        {
            const double s0 = d[(size_t) best - 1], s1 = d[(size_t) best], s2 = d[(size_t) best + 1], den = s0 - 2 * s1 + s2;
            if (std::abs (den) > 1e-12) tauF += 0.5 * (s0 - s2) / den;
        }
        conf = 1.0 - d[(size_t) best];
        f0 = dfs / tauF;
        voiced = conf > 0.6 && f0 > 60.0 && f0 < 1100.0;
    }
    double fs = 48000, dfs = 24000;
    Biquad aa;
    std::vector<float> ring, frame;
    std::vector<double> d;
    int W = 1024, w = 0, hc = 0, hop = 160, tauMin = 24, tauMax = 370;
    bool dec = false;
};

//==============================================================================
// PSOLA-Stimme mit Humanisierung
//   ratio: Tonhöhenfaktor, rho: Formantfaktor, Vibrato, Grain-Jitter, Pegel-Drift, eigener Tiefpass
class PsolaVoice
{
public:
    struct Cfg
    {
        double ratio = 1.0, rho = 1.0, delayMs = 20.0, smoothMs = 60.0, driftCents = 5.0, pan = 0.0;
        bool voicedOnly = true; uint32_t seed = 1;
        double vibRate = 0.0, vibCents = 0.0, jitter = 0.003, ampVarDb = 1.0, lpHz = 0.0;
    };

    void prepare (double sampleRate, const Cfg& c)
    {
        fs = sampleRate; cfg = c; rnd = Noise (c.seed * 2654435761u + 7u);
        D = c.delayMs * 0.001 * fs + 2.4 * (fs / 60.0) * std::max (1.0, c.rho);
        smoothC = timeCoef (c.smoothMs, fs); vC = timeCoef (25.0, fs);
        driftC = timeCoef (300.0, fs); ampC = timeCoef (500.0, fs);
        panL = std::cos ((c.pan + 1.0) * 0.25 * kPi); panR = std::sin ((c.pan + 1.0) * 0.25 * kPi);
        lpC = c.lpHz > 0 ? 1.0 - std::exp (-2.0 * kPi * c.lpHz / fs) : 1.0;
        vibPh = rnd.uni();
        reset();
    }
    void reset()
    {
        for (auto& g : grains) g.on = false;
        fSm = 0; vEnv = 0; drift = driftTarget = 0; amp = ampTarget = 0; cnt = 0; next = -1; haveLast = false; lpZ = 0;
    }
    double panL = 0.707, panR = 0.707;

    inline double process (const History& h, const PitchTracker& pt)
    {
        const long long t = h.now();
        if (pt.voiced) fSm = (fSm <= 0) ? pt.f0 : fSm + smoothC * (pt.f0 - fSm);
        vEnv += vC * ((pt.voiced ? 1.0 : 0.0) - vEnv);
        if (++cnt >= 1500) { cnt = 0; driftTarget = rnd.next() * cfg.driftCents; ampTarget = rnd.next() * cfg.ampVarDb; }
        drift += driftC * (driftTarget - drift);
        amp += ampC * (ampTarget - amp);
        vibPh += cfg.vibRate / fs; vibPh -= std::floor (vibPh);

        if (next < 0) next = (double) t;
        if ((double) t >= next) spawn (t, pt);

        double y = 0;
        for (auto& g : grains)
        {
            if (! g.on) continue;
            const double k = (double) t - g.start;
            if (k >= g.len) { g.on = false; continue; }
            double win;
            if (g.flat)
            {
                const double c = g.len - g.spacing;
                win = k < c ? 0.5 - 0.5 * std::cos (kPi * k / c) : (k > g.len - c ? 0.5 - 0.5 * std::cos (kPi * (g.len - k) / c) : 1.0);
            }
            else win = 0.5 - 0.5 * std::cos (2.0 * kPi * k / g.len);
            y += win * g.gain * h.at (g.center + (k - 0.5 * g.len) * cfg.rho);
        }
        y *= (cfg.voicedOnly ? vEnv : (0.35 + 0.65 * vEnv)) * dbToGain (amp);
        lpZ += lpC * (y - lpZ);
        return lpZ;
    }

private:
    struct Grain { bool on = false, flat = false; double start = 0, len = 0, center = 0, gain = 0, spacing = 0; };

    void spawn (long long t, const PitchTracker& pt)
    {
        const bool v = pt.voiced;
        double Pin = v ? fs / pt.f0 : (fSm > 0 ? fs / fSm : 0.008 * fs);
        Pin = std::clamp (Pin, fs / 1100.0, fs / 60.0);
        double Pout = Pin;
        if (v || fSm > 0)
        {
            const double vib = cfg.vibCents * std::sin (2.0 * kPi * vibPh);
            Pout = fs / ((fSm > 0 ? fSm : fs / Pin) * cfg.ratio * std::pow (2.0, (drift + vib) / 1200.0));
        }
        if (! v) Pout = Pin * (0.85 + 0.3 * rnd.uni());
        Pout *= 1.0 + cfg.jitter * rnd.next();

        const double target = (double) t - D;
        double readPos = target;
        if (v && haveLast && std::abs (target - lastRead) < 6.0 * Pin)
            readPos = lastRead + std::round ((target - lastRead) / Pin) * Pin;
        lastRead = readPos; haveLast = true;

        Grain* slot = &grains[0];
        for (auto& g : grains) if (! g.on) { slot = &g; break; }
        slot->on = true; slot->start = (double) t; slot->center = readPos; slot->spacing = Pout;
        if (cfg.ratio < 0.99 && v)
        {   // tiefer: weiche, lückenlose Übergänge statt harter Pulse -> weniger „Roboter“
            slot->flat = true; slot->len = Pout * 1.35; slot->gain = 1.0;
        }
        else
        {
            slot->flat = false; slot->len = 2.0 * Pin; slot->gain = std::clamp (2.0 * Pout / slot->len, 0.25, 1.5);
        }
        next += Pout;
        if (next < (double) t) next = (double) t + Pout;
    }

    double fs = 48000, D = 1000, smoothC = 0, vC = 0, driftC = 0, ampC = 0, lpC = 1;
    double fSm = 0, vEnv = 0, drift = 0, driftTarget = 0, amp = 0, ampTarget = 0, next = -1, lastRead = 0, vibPh = 0, lpZ = 0;
    int cnt = 0;
    bool haveLast = false;
    Cfg cfg;
    Noise rnd;
    std::array<Grain, 10> grains;
};

//==============================================================================
class VoiceLayer
{
public:
    struct Setup
    {
        std::vector<PsolaVoice::Cfg> voices;
        double hp = 200, lp = 5000, gain = 1.0;
        bool useRoom = false; double roomSize = 1, roomRt = 1, roomDamp = 5000, roomPre = 10, roomWet = 0.3, dry = 1.0;
    };
    void prepare (double sampleRate, const Setup& s)
    {
        fs = sampleRate; setup = s; voices.clear();
        for (auto& c : s.voices) { auto v = std::make_unique<PsolaVoice>(); v->prepare (fs, c); voices.push_back (std::move (v)); }
        hp1.highPass (fs, s.hp); hp2.highPass (fs, s.hp); lp1.lowPass (fs, s.lp); lp2.lowPass (fs, s.lp);
        room.prepare (fs);
        if (s.useRoom) room.configureCustom (s.roomSize, s.roomRt, s.roomDamp, s.roomPre, 0.7);
        norm = s.gain / std::sqrt ((double) std::max<size_t> (1, voices.size()));
        reset();
    }
    void reset() { for (auto& v : voices) v->reset(); hp1.reset(); hp2.reset(); lp1.reset(); lp2.reset(); room.reset(); }

    inline void process (const History& h, const PitchTracker& pt, double& outL, double& outR)
    {
        double l = 0, r = 0;
        for (auto& v : voices) { const double y = v->process (h, pt); l += y * v->panL; r += y * v->panR; }
        l = lp2.process (lp1.process (hp2.process (hp1.process (l * norm, 0), 0), 0), 0);
        r = lp2.process (lp1.process (hp2.process (hp1.process (r * norm, 1), 1), 1), 1);
        if (setup.useRoom)
        {
            double rl = 0, rr = 0; room.process (l, r, 2, rl, rr, 1.0, 0.0);
            l = l * setup.dry + rl * setup.roomWet; r = r * setup.dry + rr * setup.roomWet;
        }
        outL = l; outR = r;
        level += 0.001 * (std::abs (l) + std::abs (r) - level);
    }
    double level = 0;
private:
    double fs = 48000, norm = 1;
    Setup setup;
    std::vector<std::unique_ptr<PsolaVoice>> voices;
    Biquad hp1, hp2, lp1, lp2;
    FdnReverb room;
};

//==============================================================================
// Whisper Double: echte Kopie der Stimme, hochgefiltert und „gehaucht“ (Rausch-AM), breit
class WhisperDouble
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hp1.highPass (fs, 2200); hp2.highPass (fs, 2200); lp.lowPass (fs, 13000);
        smL.lowPass (fs, 3000, 0.5); smR.lowPass (fs, 3000, 0.5);
        for (auto& d : dl) d.prepare ((int) (0.03 * fs));
        reset();
    }
    void reset() { hp1.reset(); hp2.reset(); lp.reset(); smL.reset(); smR.reset(); for (auto& d : dl) d.reset(); }
    inline void process (double mono, double& outL, double& outR)
    {
        const double hi = lp.process (hp2.process (hp1.process (mono, 0), 0), 0);
        const double nL = smL.process (nzL.next(), 0) * 2.5, nR = smR.process (nzR.next(), 0) * 2.5;   // breitbandige Hauch-Modulation
        double l = hi * (0.25 + 0.75 * nL), r = hi * (0.25 + 0.75 * nR);
        l = l / (1.0 + std::abs (l) * 6.0); r = r / (1.0 + std::abs (r) * 6.0);           // Zischspitzen zähmen
        dl[0].push (l); dl[1].push (r);
        outL = dl[0].readInt ((int) (0.011 * fs)) * 2.2; outR = dl[1].readInt ((int) (0.017 * fs)) * 2.2;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    double fs = 48000;
    Biquad hp1, hp2, lp, smL, smR;
    std::array<DelayLine, 2> dl;
    Noise nzL { 31u }, nzR { 77777u };
};

//==============================================================================
// Hum Pad: gesummter Pad (mm/oo), folgt der Melodie, schwillt sanft
class HumPad
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        glideC = timeCoef (120.0, fs); attC = timeCoef (180.0, fs); relC = timeCoef (900.0, fs); gateC = timeCoef (60.0, fs);
        f1.peak (fs, 320, 1.4, 6.0); f2.peak (fs, 900, 2.0, 2.5); lp1.lowPass (fs, 2400); lp2.lowPass (fs, 2400);
        room.prepare (fs); room.configureCustom (1.1, 2.4, 3500, 15, 0.7, 1.0, 1.2);
        reset();
    }
    void reset() { f = 0; env = 0; gate = 0; ph.fill (0.0); f1.reset(); f2.reset(); lp1.reset(); lp2.reset(); room.reset(); }

    inline void process (double mono, const PitchTracker& pt, double& outL, double& outR)
    {
        if (pt.voiced) f = (f <= 0) ? pt.f0 : f + glideC * (pt.f0 - f);
        gate += gateC * ((pt.voiced ? 1.0 : 0.0) - gate);
        const double s = std::abs (mono) * gate;
        env += (s > env ? attC : relC) * (s - env);
        double l = 0, r = 0;
        if (f > 0 && env > 1e-5)
        {
            static const double det[4] = { -7.0, 0.0, 7.0, -1200.0 };    // 3 verstimmte Stimmen + Unteroktave
            static const double pan[4] = { -0.6, 0.0, 0.6, 0.0 };
            static const double lvl[4] = { 0.8, 1.0, 0.8, 0.35 };
            for (int v = 0; v < 4; ++v)
            {
                const double fv = f * std::pow (2.0, det[v] / 1200.0);
                ph[(size_t) v] += fv / fs; ph[(size_t) v] -= std::floor (ph[(size_t) v]);
                double y = 0;
                for (int k = 1; k <= 8; ++k) { if (fv * k > 0.45 * fs) break; y += std::sin (2 * kPi * k * ph[(size_t) v]) / std::pow ((double) k, 1.6); }
                y *= lvl[v];
                l += y * std::cos ((pan[v] + 1) * 0.25 * kPi); r += y * std::sin ((pan[v] + 1) * 0.25 * kPi);
            }
            l *= env * 1.6; r *= env * 1.6;
        }
        l = lp2.process (lp1.process (f2.process (f1.process (l, 0), 0), 0), 0);
        r = lp2.process (lp1.process (f2.process (f1.process (r, 1), 1), 1), 1);
        double rl = 0, rr = 0; room.process (l, r, 2, rl, rr, 1.0, 0.0);
        outL = l * 0.8 + rl * 0.6; outR = r * 0.8 + rr * 0.6;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    double fs = 48000, glideC = 0, attC = 0, relC = 0, gateC = 0, f = 0, env = 0, gate = 0;
    std::array<double, 4> ph {};
    Biquad f1, f2, lp1, lp2;
    FdnReverb room;
};

//==============================================================================
// Infinite Pad: die ganze Stimme in einem sehr langen, modulierten, dunklen Hall
class InfinitePad
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hp.highPass (fs, 250); lp.lowPass (fs, 6000);
        a.prepare (fs); a.configureCustom (1.7, 16.0, 3200, 25, 0.75, 1.2, 2.2);
        b.prepare (fs); b.configureCustom (1.45, 13.0, 2600, 40, 0.75, 1.0, 2.8);
        reset();
    }
    void reset() { hp.reset(); lp.reset(); a.reset(); b.reset(); }
    inline void process (double mono, double& outL, double& outR)
    {
        const double x = lp.process (hp.process (mono, 0), 0);
        double l1 = 0, r1 = 0, l2 = 0, r2 = 0;
        a.process (x, x, 2, l1, r1, 1.0, 0.0);
        b.process (x, x, 2, l2, r2, 1.0, 0.0);
        outL = (l1 + r2) * 0.7; outR = (r1 + l2) * 0.7;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    double fs = 48000;
    Biquad hp, lp;
    FdnReverb a, b;
};

//==============================================================================
// Einfacher Pitch-Shifter (zwei gekreuzte Lesezeiger), für Shimmer
class SimpleShifter
{
public:
    void prepare (double fs_, double ratio_) { fs = fs_; ratio = ratio_; win = 0.05 * fs; line.prepare ((int) (win * 2) + 16); ph = 0; }
    void reset() { line.reset(); ph = 0; }
    inline double process (double x)
    {
        line.push (x);
        ph += (1.0 - ratio) / win; ph -= std::floor (ph);
        const double p2 = std::fmod (ph + 0.5, 1.0);
        const double a = line.read (1.0 + ph * win), b = line.read (1.0 + p2 * win);
        const double wa = std::sin (kPi * ph), wb = std::sin (kPi * p2);
        return a * wa * wa + b * wb * wb;
    }
private:
    double fs = 48000, ratio = 2, win = 2400, ph = 0;
    DelayLine line;
};

// Shimmer Reverb: Oktave-hoch im Feedback des Halls
class ShimmerReverb
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        rev.prepare (fs); rev.configureCustom (1.4, 6.0, 7000, 12, 0.72, 1.0, 1.0);
        shift.prepare (fs, 2.0);
        hp.highPass (fs, 300); fbHP.highPass (fs, 500); fbLP.lowPass (fs, 9000);
        reset();
    }
    void reset() { rev.reset(); shift.reset(); hp.reset(); fbHP.reset(); fbLP.reset(); fb = 0; }
    inline void process (double mono, double& outL, double& outR)
    {
        const double in = hp.process (mono, 0) + 0.5 * std::tanh (fb * 9.0);
        double l = 0, r = 0; rev.process (in, in, 2, l, r, 1.0, 0.0);
        fb = fbLP.process (fbHP.process (shift.process (0.5 * (l + r)), 0), 0);
        outL = l * 0.7 + fb * 0.5; outR = r * 0.7 + fb * 0.5;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    double fs = 48000, fb = 0;
    FdnReverb rev; SimpleShifter shift; Biquad hp, fbHP, fbLP;
};

//==============================================================================
// Reverse Delay: Segmente der Länge T werden rückwärts nach dem Wort abgespielt (keine Latenz)
class ReverseDelay
{
public:
    static double lengthSeconds (int div, double bpm)
    {
        static const double q[3] = { 2.0, 1.0, 0.5 };   // 1/2, 1/4, 1/8
        return std::clamp (q[std::clamp (div, 0, 2)] * 60.0 / std::clamp (bpm, 30.0, 300.0), 0.08, 2.5);
    }
    void prepare (double sampleRate)
    {
        fs = sampleRate; line.prepare ((int) (5.2 * fs)); dr.prepare ((int) (0.03 * fs));
        hp.highPass (fs, 200); lp.lowPass (fs, 8000);
        reset();
    }
    void reset() { line.reset(); dr.reset(); hp.reset(); lp.reset(); ph = 0; fb = 0; }
    inline void process (double mono, int div, double bpm, double& outL, double& outR)
    {
        const double T = lengthSeconds (div, bpm) * fs;
        line.push (hp.process (mono, 0) + fb * 0.35);
        ph += 1.0 / T; ph -= std::floor (ph);
        const double p2 = std::fmod (ph + 0.5, 1.0);
        const double a = line.read (1.0 + 2.0 * ph * T), b = line.read (1.0 + 2.0 * p2 * T);
        const double wa = std::sin (kPi * ph), wb = std::sin (kPi * p2);
        const double y = lp.process (a * wa * wa + b * wb * wb, 0);
        fb = y;
        dr.push (y);
        outL = y * 0.9; outR = dr.readInt ((int) (0.015 * fs)) * 0.9;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    double fs = 48000, ph = 0, fb = 0;
    DelayLine line, dr;
    Biquad hp, lp;
};

//==============================================================================
enum CreativeFx { cfOctave = 0, cfDouble, cfChoir, cfWhisper, cfHum, cfStadium, cfPad, cfShimmer, cfRevDelay, cfCount };

struct CreativeParams
{
    std::array<float, cfCount> level {};   // 0..1 (Fader)
    int reverseDiv = 1;
    double bpm = 120;
};

struct CreativeMeters { std::array<float, cfCount> level {}; float pitch = 0; bool voiced = false; };

class CreativeRack
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hist.prepare ((int) (1.0 * fs) + 16);
        tracker.prepare (fs);
        whisper.prepare (fs); hum.prepare (fs); pad.prepare (fs); shimmer.prepare (fs); revDelay.prepare (fs);
        Noise r (777u);

        { VoiceLayer::Setup s; s.hp = 120; s.lp = 2600; s.gain = 1.25;
          PsolaVoice::Cfg a; a.ratio = 0.5; a.rho = 0.93; a.delayMs = 18; a.smoothMs = 18; a.driftCents = 5; a.pan = -0.85; a.seed = 11; a.jitter = 0.004; a.ampVarDb = 1.0;
          PsolaVoice::Cfg b = a; b.delayMs = 31; b.pan = 0.85; b.seed = 12; b.rho = 0.95;
          s.voices = { a, b };
          octave.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 100; s.lp = 12000; s.gain = 1.0;
          const double dl[3] = { 14, 24, 33 }, pans[3] = { -0.85, 0.85, -0.25 }, rho[3] = { 0.98, 1.02, 1.0 }, lp[3] = { 9000, 7500, 0 };
          for (int i = 0; i < 3; ++i)
          { PsolaVoice::Cfg c; c.ratio = 1.0; c.rho = rho[i]; c.delayMs = dl[i]; c.smoothMs = 35; c.driftCents = 7; c.pan = pans[i]; c.voicedOnly = false;
            c.seed = (uint32_t) (31 + i); c.jitter = 0.003; c.ampVarDb = 1.5; c.lpHz = lp[i]; s.voices.push_back (c); }
          doubles.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 300; s.lp = 10000; s.gain = 1.1; s.useRoom = true; s.roomSize = 0.7; s.roomRt = 1.1; s.roomDamp = 6500; s.roomPre = 6; s.roomWet = 0.35;
          const double pans[6] = { -0.9, -0.55, -0.2, 0.2, 0.55, 0.9 }, dl[6] = { 8, 14, 11, 19, 10, 22 }, rho[6] = { 1.08, 1.15, 1.20, 1.10, 1.18, 1.12 };
          const double vr[6] = { 5.1, 4.6, 5.6, 4.9, 5.3, 4.4 }, vc[6] = { 10, 14, 8, 12, 9, 15 }, lp[6] = { 7000, 9000, 6000, 8000, 10000, 6500 };
          for (int i = 0; i < 6; ++i)
          { PsolaVoice::Cfg c; c.ratio = 2.0; c.rho = rho[i]; c.delayMs = dl[i]; c.smoothMs = 60; c.driftCents = 8; c.pan = pans[i]; c.seed = (uint32_t) (21 + i);
            c.vibRate = vr[i]; c.vibCents = vc[i]; c.jitter = 0.004; c.ampVarDb = 2.0; c.lpHz = lp[i]; s.voices.push_back (c); }
          choir.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 160; s.lp = 7000; s.gain = 1.4; s.useRoom = true; s.roomSize = 1.7; s.roomRt = 3.4; s.roomDamp = 3800; s.roomPre = 45; s.roomWet = 0.85; s.dry = 0.6;
          for (int i = 0; i < 16; ++i)
          { const bool low = i % 3 == 2;
            PsolaVoice::Cfg c; c.ratio = low ? 0.5 : 1.0; c.rho = low ? 0.9 + 0.1 * r.uni() : 0.85 + 0.3 * r.uni(); c.delayMs = 15.0 + 45.0 * r.uni();
            c.smoothMs = 50.0 + 60.0 * r.uni(); c.driftCents = 18; c.pan = (i / 15.0) * 2.0 - 1.0; c.seed = (uint32_t) (101 + i);
            c.vibRate = 4.0 + 2.0 * r.uni(); c.vibCents = 6.0 + 14.0 * r.uni(); c.jitter = 0.006; c.ampVarDb = 3.0; c.lpHz = 4000.0 + 5000.0 * r.uni();
            s.voices.push_back (c); }
          stadium.prepare (fs, s); }

        smC = timeCoef (25.0, fs);
        reset();
    }

    void reset()
    {
        hist.reset(); tracker.reset();
        octave.reset(); doubles.reset(); choir.reset(); stadium.reset();
        whisper.reset(); hum.reset(); pad.reset(); shimmer.reset(); revDelay.reset();
        lv.fill (0.0);
    }

    void setParams (const CreativeParams& p) { prm = p; }

    inline void process (double& l, double& r, int numCh)
    {
        const double m = numCh > 1 ? 0.5 * (l + r) : l;
        bool any = false;
        for (int i = 0; i < cfCount; ++i) { lv[(size_t) i] += smC * (prm.level[(size_t) i] - lv[(size_t) i]); if (lv[(size_t) i] > 1e-4) any = true; }
        if (! any) return;

        hist.push (m);
        auto on = [this] (int i) { return lv[(size_t) i] > 1e-4; };
        if (on (cfOctave) || on (cfDouble) || on (cfChoir) || on (cfStadium) || on (cfHum)) tracker.push (m);

        auto gain = [] (double v) { return 2.0 * v * v; };   // 0 .. +6 dB
        double addL = 0, addR = 0, a, b;
        if (on (cfOctave))   { octave.process (hist, tracker, a, b);   addL += a * gain (lv[cfOctave]);   addR += b * gain (lv[cfOctave]); }
        if (on (cfDouble))   { doubles.process (hist, tracker, a, b);  addL += a * gain (lv[cfDouble]);   addR += b * gain (lv[cfDouble]); }
        if (on (cfChoir))    { choir.process (hist, tracker, a, b);    addL += a * gain (lv[cfChoir]);    addR += b * gain (lv[cfChoir]); }
        if (on (cfWhisper))  { whisper.process (m, a, b);              addL += a * gain (lv[cfWhisper]);  addR += b * gain (lv[cfWhisper]); }
        if (on (cfHum))      { hum.process (m, tracker, a, b);         addL += a * gain (lv[cfHum]);      addR += b * gain (lv[cfHum]); }
        if (on (cfStadium))  { stadium.process (hist, tracker, a, b);  addL += a * gain (lv[cfStadium]);  addR += b * gain (lv[cfStadium]); }
        if (on (cfPad))      { pad.process (m, a, b);                  addL += a * gain (lv[cfPad]);      addR += b * gain (lv[cfPad]); }
        if (on (cfShimmer))  { shimmer.process (m, a, b);              addL += a * gain (lv[cfShimmer]);  addR += b * gain (lv[cfShimmer]); }
        if (on (cfRevDelay)) { revDelay.process (m, prm.reverseDiv, prm.bpm, a, b); addL += a * gain (lv[cfRevDelay]); addR += b * gain (lv[cfRevDelay]); }

        l += addL;
        if (numCh > 1) r += addR; else l += addR;
    }

    CreativeMeters meters() const
    {
        CreativeMeters c;
        c.level = { (float) octave.level, (float) doubles.level, (float) choir.level, (float) whisper.level, (float) hum.level,
                    (float) stadium.level, (float) pad.level, (float) shimmer.level, (float) revDelay.level };
        c.pitch = (float) (tracker.voiced ? tracker.f0 : 0.0); c.voiced = tracker.voiced;
        return c;
    }

private:
    double fs = 48000, smC = 0.001;
    CreativeParams prm;
    History hist;
    PitchTracker tracker;
    VoiceLayer octave, doubles, choir, stadium;
    WhisperDouble whisper; HumPad hum; InfinitePad pad; ShimmerReverb shimmer; ReverseDelay revDelay;
    std::array<double, cfCount> lv {};
};

} // namespace km
