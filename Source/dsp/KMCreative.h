// KieseMusic Vocal Push – CREATIVE: ergänzende Layer-Effekte (laufen mit Basis-Samplerate)
//
//   WIDE SUB-OCTAVE  – Oktave tiefer, Formanten bleiben (PSOLA), breit L/R, HP 200 / LP 4,5k
//   KINDERCHOR       – Oktave höher, Formanten nur leicht angehoben, 6 Stimmen mit eigener
//                      Tonhöhen-Glättung (folgen nicht jedem Wackler), Zeitversatz, Stereo-Spread
//   BREATHING STEREO – Hauch-/Rauschanteil der Stimme spektral nachgebildet, breit
//   SPECTRAL FREEZE  – gehaltene Vokale werden automatisch eingefroren -> schwebender Teppich
//   REVERSE HALL     – rückwärts anschwellender Hall, endet genau wenn das Wort beginnt (Lookahead)
//   STADIUM CHANT    – 16 „Menschen“ (Unisono + Oktave tiefer), Timing/Tonhöhe/Formant variieren,
//                      großer Stadion-Raum
#pragma once
#include "KMSpace.h"
#include <memory>

namespace km
{

//==============================================================================
// Eingangsspeicher mit absoluter Zeitachse
class History
{
public:
    void prepare (int minSize)
    {
        int s = 1; while (s < minSize) s <<= 1;
        buf.assign ((size_t) s, 0.0f); mask = s - 1; n = 0;
    }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); n = 0; }
    inline void push (double x) { buf[(size_t) (n & mask)] = (float) x; ++n; }
    long long now() const { return n; }                       // Index des nächsten Samples
    inline double at (double pos) const
    {
        const double maxPos = (double) (n - 3), minPos = (double) (n - (long long) mask + 3);
        pos = std::clamp (pos, minPos, maxPos);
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

        const int len = W - tauMax - 1;
        const int base = W - len - tauMax - 1;
        d[0] = 0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double s = 0;
            const float* a = frame.data() + base;
            const float* b = frame.data() + base + tau;
            for (int j = 0; j < len; ++j) { const double df = (double) a[j] - b[j]; s += df * df; }
            d[(size_t) tau] = s;
        }
        // kumulative Normierung
        double run = 0;
        d[0] = 1.0;
        for (int tau = 1; tau <= tauMax; ++tau) { run += d[(size_t) tau]; d[(size_t) tau] = run > 0 ? d[(size_t) tau] * tau / run : 1.0; }

        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (d[(size_t) tau] < 0.15)
            {
                while (tau + 1 < tauMax && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau;
                best = tau; break;
            }
        if (best < 0)
        {
            best = tauMin;
            for (int tau = tauMin; tau < tauMax; ++tau) if (d[(size_t) tau] < d[(size_t) best]) best = tau;
            if (d[(size_t) best] > 0.35) { voiced = false; conf = 1.0 - d[(size_t) best]; return; }
        }
        double tauF = best;
        if (best > 1 && best < tauMax)
        {
            const double s0 = d[(size_t) best - 1], s1 = d[(size_t) best], s2 = d[(size_t) best + 1];
            const double den = s0 - 2 * s1 + s2;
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
// PSOLA-Stimme: Tonhöhe über Grain-Abstand, Formanten bleiben (rho = Formant-Faktor)
class PsolaVoice
{
public:
    struct Cfg { double ratio = 1.0, rho = 1.0, delayMs = 20.0, smoothMs = 60.0, driftCents = 5.0, pan = 0.0; bool voicedOnly = true; uint32_t seed = 1; };

    void prepare (double sampleRate, const Cfg& c)
    {
        fs = sampleRate; cfg = c; rnd = Noise (c.seed * 2654435761u + 7u);
        D = c.delayMs * 0.001 * fs + 2.2 * (fs / 60.0) * std::max (1.0, c.rho);
        smoothC = timeCoef (c.smoothMs, fs);
        vC = timeCoef (25.0, fs);
        driftC = timeCoef (400.0, fs);
        panL = std::cos ((c.pan + 1.0) * 0.25 * kPi); panR = std::sin ((c.pan + 1.0) * 0.25 * kPi);
        reset();
    }
    void reset()
    {
        for (auto& g : grains) g.on = false;
        fSm = 0; vEnv = 0; drift = 0; driftTarget = 0; driftCount = 0; next = -1; haveLast = false;
    }

    double panL = 0.707, panR = 0.707;

    inline double process (const History& h, const PitchTracker& pt)
    {
        const long long t = h.now();
        if (pt.voiced) fSm = (fSm <= 0) ? pt.f0 : fSm + smoothC * (pt.f0 - fSm);
        vEnv += vC * ((pt.voiced ? 1.0 : 0.0) - vEnv);
        if (++driftCount >= 2048) { driftCount = 0; driftTarget = rnd.next() * cfg.driftCents; }
        drift += driftC * (driftTarget - drift);

        if (next < 0) next = (double) t;
        if ((double) t >= next) spawn (t, pt);

        double y = 0;
        for (auto& g : grains)
        {
            if (! g.on) continue;
            const double k = (double) t - g.start;
            if (k >= g.len) { g.on = false; continue; }
            const double win = 0.5 - 0.5 * std::cos (2.0 * kPi * k / g.len);
            y += win * g.gain * h.at (g.center + (k - 0.5 * g.len) * cfg.rho);
        }
        return y * (cfg.voicedOnly ? vEnv : (0.35 + 0.65 * vEnv));
    }

private:
    struct Grain { bool on = false; double start = 0, len = 0, center = 0, gain = 0; };

    void spawn (long long t, const PitchTracker& pt)
    {
        const bool v = pt.voiced;
        double Pin = v ? fs / pt.f0 : (fSm > 0 ? fs / fSm : 0.008 * fs);
        Pin = std::clamp (Pin, fs / 1100.0, fs / 60.0);
        double Pout;
        if (v || fSm > 0)
        {
            const double fOut = (fSm > 0 ? fSm : fs / Pin) * cfg.ratio * std::pow (2.0, drift / 1200.0);
            Pout = fs / fOut;
        }
        else Pout = Pin;
        if (! v) Pout = Pin * (0.85 + 0.3 * rnd.uni());

        const double target = (double) t - D;
        double readPos = target;
        if (v && haveLast && std::abs (target - lastRead) < 6.0 * Pin)
            readPos = lastRead + std::round ((target - lastRead) / Pin) * Pin;
        lastRead = readPos; haveLast = true;

        const double len = 2.0 * Pin;
        Grain* slot = &grains[0];
        for (auto& g : grains) if (! g.on) { slot = &g; break; }
        slot->on = true; slot->start = (double) t; slot->len = len; slot->center = readPos;
        slot->gain = std::clamp (2.0 * Pout / len, 0.25, 1.5);

        next += Pout;
        if (next < (double) t) next = (double) t + Pout;
    }

    double fs = 48000, D = 1000, smoothC = 0, vC = 0, driftC = 0;
    double fSm = 0, vEnv = 0, drift = 0, driftTarget = 0, next = -1, lastRead = 0;
    int driftCount = 0;
    bool haveLast = false;
    Cfg cfg;
    Noise rnd;
    std::array<Grain, 10> grains;
};

//==============================================================================
// Gruppe aus PSOLA-Stimmen mit Filter und optionalem Raum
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
        fs = sampleRate; setup = s;
        voices.clear();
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
            double rl = 0, rr = 0;
            room.process (l, r, 2, rl, rr, 1.0, 0.0);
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
// Breathing Stereo: Hauch spektral nachgebildet (8 Bänder 3–14 kHz), L/R dekorreliert
class BreathStereo
{
public:
    static constexpr int kB = 8;
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (int b = 0; b < kB; ++b)
        {
            const double f = 3000.0 * std::pow (std::min (14000.0, 0.42 * fs) / 3000.0, b / double (kB - 1));
            det[(size_t) b].bandPass (fs, f, 2.5);
            nl[(size_t) b].bandPass (fs, f, 2.5);
            nr[(size_t) b].bandPass (fs, f, 2.5);
        }
        att = timeCoef (4.0, fs); rel = timeCoef (70.0, fs);
        reset();
    }
    void reset() { for (int b = 0; b < kB; ++b) { det[(size_t) b].reset(); nl[(size_t) b].reset(); nr[(size_t) b].reset(); } env.fill (0); }

    inline void process (double mono, double& outL, double& outR)
    {
        double l = 0, r = 0;
        const double wl = noiseL.next(), wr = noiseR.next();
        for (int b = 0; b < kB; ++b)
        {
            const double s = std::abs (det[(size_t) b].process (mono, 0));
            auto& e = env[(size_t) b];
            e += (s > e ? att : rel) * (s - e);
            const double ec = e / (1.0 + e * 10.0);                     // Zischspitzen weich begrenzen
            l += nl[(size_t) b].process (wl, 0) * ec;
            r += nr[(size_t) b].process (wr, 0) * ec;
        }
        outL = l * 5.0; outR = r * 5.0;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;

private:
    double fs = 48000, att = 0, rel = 0;
    std::array<Biquad, kB> det, nl, nr;
    std::array<double, kB> env {};
    Noise noiseL { 111u }, noiseR { 987654u };
};

//==============================================================================
// Spectral Freeze: friert gehaltene Vokale automatisch ein (Granular-Wolke aus einem Schnappschuss)
class SpectralFreeze
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        capLen = (int) (0.09 * fs);
        for (auto& c : cap) c.assign ((size_t) capLen, 0.0f);
        gLen = capLen * 2 / 3; hopLen = std::max (1, gLen / 4);
        attC = timeCoef (300.0, fs); relC = timeCoef (2800.0, fs);
        hp.highPass (fs, 250.0); lp.lowPass (fs, 4500.0);
        room.prepare (fs); room.configureCustom (1.0, 2.5, 4000.0, 20.0, 0.7);
        reset();
    }
    void reset()
    {
        for (auto& g : grains) g.on = false;
        noteLog = 0; holdTime = 0; captured = false; haveCapture = false; envV = 0; hopCount = 0; cur = 0;
        hp.reset(); lp.reset(); room.reset();
    }

    inline void process (const History& h, const PitchTracker& pt, double& outL, double& outR)
    {
        // gehaltene Note erkennen
        bool held = false;
        if (pt.voiced && pt.conf > 0.75)
        {
            const double lg = std::log2 (pt.f0);
            if (noteLog != 0 && std::abs (lg - noteLog) * 1200.0 < 45.0) { holdTime += 1.0 / fs; noteLog += 0.001 * (lg - noteLog); }
            else { noteLog = lg; holdTime = 0; captured = false; }
            held = holdTime > 0.22;
        }
        else { holdTime = 0; captured = false; }

        if (held && ! captured)
        {
            captured = true; cur ^= 1;
            const long long t = h.now();
            for (int i = 0; i < capLen; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * i / (capLen - 1));
                cap[(size_t) cur][(size_t) i] = (float) (h.at ((double) (t - capLen - 4 + i)) * w);
            }
            haveCapture = true;
        }
        envV += ((held ? 1.0 : 0.0) > envV ? attC : relC) * ((held ? 1.0 : 0.0) - envV);

        double l = 0, r = 0;
        if (haveCapture && envV > 1e-4)
        {
            if (++hopCount >= hopLen)
            {
                hopCount = 0;
                Grain* slot = &grains[0];
                for (auto& g : grains) if (! g.on) { slot = &g; break; }
                slot->on = true; slot->k = 0; slot->buf = cur;
                slot->pos = rnd.uni() * (capLen - gLen * 1.05 - 4);
                slot->rho = std::pow (2.0, rnd.next() * 4.0 / 1200.0);
                const double pan = rnd.next() * 0.8;
                slot->pl = std::cos ((pan + 1) * 0.25 * kPi); slot->pr = std::sin ((pan + 1) * 0.25 * kPi);
            }
            for (auto& g : grains)
            {
                if (! g.on) continue;
                if (g.k >= gLen) { g.on = false; continue; }
                const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * g.k / gLen);
                const double p = g.pos + g.k * g.rho;
                const int i = (int) p; const double f = p - i;
                const auto& c = cap[(size_t) g.buf];
                const double s = (i + 1 < capLen) ? c[(size_t) i] * (1 - f) + c[(size_t) i + 1] * f : 0.0;
                l += s * w * g.pl; r += s * w * g.pr;
                ++g.k;
            }
            l *= 0.5 * envV; r *= 0.5 * envV;
        }
        l = lp.process (hp.process (l, 0), 0);
        r = lp.process (hp.process (r, 1), 1);
        double rl = 0, rr = 0;
        room.process (l, r, 2, rl, rr, 1.0, 0.0);
        outL = l * 0.8 + rl * 0.7; outR = r * 0.8 + rr * 0.7;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
    double holdProgress() const { return std::min (1.0, holdTime / 0.22); }
    double envelope() const { return envV; }

private:
    struct Grain { bool on = false; int k = 0, buf = 0; double pos = 0, rho = 1, pl = 0.7, pr = 0.7; };
    double fs = 48000, attC = 0, relC = 0, noteLog = 0, holdTime = 0, envV = 0;
    int capLen = 4096, gLen = 2048, hopLen = 512, hopCount = 0, cur = 0;
    bool captured = false, haveCapture = false;
    std::array<std::vector<float>, 2> cap;
    std::array<Grain, 12> grains;
    Biquad hp, lp;
    FdnReverb room;
    Noise rnd { 4242u };
};

//==============================================================================
// Reverse Hall: Hall der kommenden Silbe wird vorab berechnet und rückwärts abgespielt,
// sodass er genau zum Wortanfang endet. Benötigt Lookahead = 1,07 * Länge + 120 ms.
class ReverseHall
{
public:
    static constexpr int kSlots = 4;
    static constexpr double kCaptureSec = 0.12;
    static constexpr int kRenderSpeed = 16;

    static double lengthSeconds (int div, double bpm)
    {
        static const double q[3] = { 2.0, 1.0, 0.5 };   // 1/2, 1/4, 1/8
        return std::clamp (q[std::clamp (div, 0, 2)] * 60.0 / std::clamp (bpm, 30.0, 300.0), 0.08, 2.5);
    }
    static int lookaheadFor (double fs, int div, double bpm)
    {
        return (int) std::ceil ((1.07 * lengthSeconds (div, bpm) + kCaptureSec) * fs) + 64;
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        const int maxLen = (int) (2.6 * fs);
        for (auto& s : slots)
        {
            s.render[0].assign ((size_t) maxLen, 0.0f); s.render[1].assign ((size_t) maxLen, 0.0f);
            s.snip.assign ((size_t) (kCaptureSec * fs) + 8, 0.0f);
            s.rev.prepare (fs);
        }
        fAtt = timeCoef (1.0, fs); fRel = timeCoef (40.0, fs); sRel = timeCoef (300.0, fs);
        reset();
    }
    void reset() { for (auto& s : slots) s.state = Idle; envF = envS = 0; lastOnset = -1000000000LL; }

    // xNow: unverzögerter Eingang zur Zeit t; lookahead L; Ergebnis wird zur Ausgabezeit addiert
    inline void process (long long t, double xNow, int L, int div, double bpm, double& outL, double& outR)
    {
        const double T = lengthSeconds (div, bpm);
        const int Tlen = (int) (T * fs);
        const double s = std::abs (xNow);
        envF += (s > envF ? fAtt : fRel) * (s - envF);
        envS += (s > envS ? fAtt * 0.05 : sRel) * (s - envS);
        const double lf = gainToDb (envF), ls = gainToDb (envS);

        if (L > 0 && lf > -42.0 && lf - ls > 8.0 && (double) (t - lastOnset) > 0.6 * T * fs)
            for (auto& sl : slots)
                if (sl.state == Idle)
                {
                    sl.state = Capturing; sl.onset = t; sl.i = 0; sl.len = Tlen; sl.lookahead = L;
                    sl.rev.reset(); sl.rev.configureCustom (1.2, T * 1.1, 5000.0, 0.0, 0.7);
                    lastOnset = t;
                    break;
                }

        outL = outR = 0;
        const int capN = (int) (kCaptureSec * fs);
        for (auto& sl : slots)
        {
            switch (sl.state)
            {
                case Capturing:
                {
                    const double fadeK = sl.i > capN - (int) (0.01 * fs) ? (capN - sl.i) / (0.01 * fs) : 1.0;
                    sl.snip[(size_t) sl.i] = (float) (xNow * fadeK);
                    if (++sl.i >= capN) { sl.state = Rendering; sl.i = 0; }
                    break;
                }
                case Rendering:
                    for (int k = 0; k < kRenderSpeed && sl.i < sl.len; ++k, ++sl.i)
                    {
                        const double in = sl.i < capN ? sl.snip[(size_t) sl.i] : 0.0;
                        double l = 0, r = 0;
                        sl.rev.process (in, in, 2, l, r, 1.0, 0.0);
                        sl.render[0][(size_t) sl.i] = (float) l; sl.render[1][(size_t) sl.i] = (float) r;
                    }
                    if (sl.i >= sl.len) { sl.state = Waiting; }
                    break;
                case Waiting:
                    if (t >= sl.onset + sl.lookahead - sl.len) { sl.state = Playing; sl.i = 0; }
                    break;
                case Playing:
                {
                    const int idx = sl.len - 1 - sl.i;
                    const double fin  = std::min (1.0, sl.i / (0.05 * sl.len));
                    const double fout = std::min (1.0, (sl.len - sl.i) / (0.008 * fs));
                    const double g = fin * fout * 2.0;
                    outL += sl.render[0][(size_t) idx] * g; outR += sl.render[1][(size_t) idx] * g;
                    if (++sl.i >= sl.len) sl.state = Idle;
                    break;
                }
                default: break;
            }
            // Slot verpasst (z. B. Tempo/Lookahead geändert)
            if (sl.state == Rendering && t > sl.onset + sl.lookahead - sl.len) sl.state = Idle;
        }
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;

private:
    enum State { Idle, Capturing, Rendering, Waiting, Playing };
    struct Slot
    {
        State state = Idle; long long onset = 0; int i = 0, len = 0, lookahead = 0;
        std::array<std::vector<float>, 2> render; std::vector<float> snip; FdnReverb rev;
    };
    double fs = 48000, envF = 0, envS = 0, fAtt = 0, fRel = 0, sRel = 0;
    long long lastOnset = 0;
    std::array<Slot, kSlots> slots;
};

//==============================================================================
struct CreativeParams
{
    float sub = 0, choir = 0, breath = 0, freeze = 0, reverse = 0, stadium = 0;   // 0..1 (Fader)
    int reverseDiv = 1;
    double bpm = 120;
};

struct CreativeMeters { float sub = 0, choir = 0, breath = 0, freeze = 0, freezeHold = 0, reverse = 0, stadium = 0, pitch = 0; bool voiced = false; };

// Alle Creative-Effekte + Lookahead für den Reverse Hall
class CreativeRack
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hist.prepare ((int) (1.0 * fs) + 16);
        tracker.prepare (fs);
        for (auto& l : look) l.prepare ((int) (3.0 * fs));
        breath.prepare (fs); freeze.prepare (fs); reverse.prepare (fs);

        { VoiceLayer::Setup s; s.hp = 200; s.lp = 4500; s.gain = 1.3;
          s.voices = { { 0.5, 1.0, 6.0, 25.0, 4.0, -1.0, true, 11 }, { 0.5, 1.0, 15.0, 25.0, 4.0, 1.0, true, 12 } };
          sub.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 300; s.lp = 9000; s.gain = 1.1; s.useRoom = true; s.roomSize = 0.7; s.roomRt = 1.2; s.roomDamp = 6500; s.roomPre = 8; s.roomWet = 0.4;
          const double pans[6] = { -0.9, -0.55, -0.2, 0.2, 0.55, 0.9 }, dl[6] = { 22, 38, 30, 47, 26, 58 };
          for (int i = 0; i < 6; ++i) s.voices.push_back ({ 2.0, 1.13, dl[i], 90.0, 9.0, pans[i], true, (uint32_t) (21 + i) });
          choir.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 180; s.lp = 5500; s.gain = 1.4; s.useRoom = true; s.roomSize = 1.7; s.roomRt = 3.6; s.roomDamp = 3500; s.roomPre = 55; s.roomWet = 0.9; s.dry = 0.55;
          Noise r (777u);
          for (int i = 0; i < 16; ++i)
          {
              const bool low = i % 3 == 2;                       // ca. ein Drittel singt eine Oktave tiefer
              s.voices.push_back ({ low ? 0.5 : 1.0, low ? 0.95 + 0.1 * r.uni() : 0.9 + 0.2 * r.uni(), 35.0 + 155.0 * r.uni(),
                                    140.0, 22.0, (i / 15.0) * 2.0 - 1.0, true, (uint32_t) (101 + i) });
          }
          stadium.prepare (fs, s); }

        smC = timeCoef (25.0, fs);
        reset();
    }

    void reset()
    {
        hist.reset(); tracker.reset(); for (auto& l : look) l.reset();
        sub.reset(); choir.reset(); stadium.reset(); breath.reset(); freeze.reset(); reverse.reset();
        lv.fill (0.0); t = 0;
    }

    void setParams (const CreativeParams& p) { prm = p; }

    // benötigter Lookahead (Samples) für den aktuellen Zustand
    int requiredLookahead() const { return prm.reverse > 0.005f ? ReverseHall::lookaheadFor (fs, prm.reverseDiv, prm.bpm) : 0; }
    int currentLookahead() const { return L; }

    // l/r in place: Ausgang = verzögerte Stimme + Creative-Layer
    inline void process (double& l, double& r, int numCh)
    {
        const int req = requiredLookahead();
        if (req != L && (req == 0 || L == 0 || std::abs (req - L) > (int) (0.01 * fs))) L = req;

        const double xMono = numCh > 1 ? 0.5 * (l + r) : l;
        look[0].push (l); look[1].push (r);
        double dl = L > 0 ? look[0].readInt (L) : l;
        double dr = L > 0 ? look[1].readInt (L) : r;
        const double dMono = numCh > 1 ? 0.5 * (dl + dr) : dl;

        const float targets[6] = { prm.sub, prm.choir, prm.breath, prm.freeze, prm.reverse, prm.stadium };
        bool any = false;
        for (int i = 0; i < 6; ++i) { lv[(size_t) i] += smC * (targets[i] - lv[(size_t) i]); if (lv[(size_t) i] > 1e-4) any = true; }

        hist.push (dMono);
        const bool needPitch = lv[0] > 1e-4 || lv[1] > 1e-4 || lv[3] > 1e-4 || lv[5] > 1e-4;
        if (needPitch) tracker.push (dMono);

        double addL = 0, addR = 0, a, b;
        if (any)
        {
            auto gain = [] (double v) { return 2.0 * v * v; };   // 0 .. +6 dB
            if (lv[0] > 1e-4) { sub.process (hist, tracker, a, b);     addL += a * gain (lv[0]); addR += b * gain (lv[0]); }
            if (lv[1] > 1e-4) { choir.process (hist, tracker, a, b);   addL += a * gain (lv[1]); addR += b * gain (lv[1]); }
            if (lv[2] > 1e-4) { breath.process (dMono, a, b);          addL += a * gain (lv[2]); addR += b * gain (lv[2]); }
            if (lv[3] > 1e-4) { freeze.process (hist, tracker, a, b);  addL += a * gain (lv[3]); addR += b * gain (lv[3]); }
            if (lv[5] > 1e-4) { stadium.process (hist, tracker, a, b); addL += a * gain (lv[5]); addR += b * gain (lv[5]); }
            if (lv[4] > 1e-4 || L > 0) { reverse.process (t, xMono, L, prm.reverseDiv, prm.bpm, a, b); addL += a * gain (lv[4]); addR += b * gain (lv[4]); }
        }
        ++t;

        l = dl + addL;
        if (numCh > 1) r = dr + addR; else l += addR;
    }

    CreativeMeters meters() const
    {
        CreativeMeters m;
        m.sub = (float) sub.level; m.choir = (float) choir.level; m.breath = (float) breath.level;
        m.freeze = (float) freeze.envelope(); m.freezeHold = (float) freeze.holdProgress();
        m.reverse = (float) reverse.level; m.stadium = (float) stadium.level;
        m.pitch = (float) (tracker.voiced ? tracker.f0 : 0.0); m.voiced = tracker.voiced;
        return m;
    }

private:
    double fs = 48000, smC = 0.001;
    CreativeParams prm;
    History hist;
    PitchTracker tracker;
    std::array<DelayLine, 2> look;
    VoiceLayer sub, choir, stadium;
    BreathStereo breath;
    SpectralFreeze freeze;
    ReverseHall reverse;
    std::array<double, 6> lv {};
    long long t = 0;
    int L = 0;
};

} // namespace km
