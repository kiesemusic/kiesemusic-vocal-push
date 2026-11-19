// KieseMusic Vocal Push – CREATIVE v6: ergänzende Layer-Effekte (Basis-Samplerate)
//   WARM OCTAVE · DOUBLE TRACKS · KINDERCHOR · STADIUM CHANT · MONSTER GANG · GROWL LAYER
//   VELVET PAD · VINYL GHOST · GRANULAR SHIMMER · RHYTHMIC GATE · TELEPHONE THROW · REVERSE DELAY (PRE)
// Zeitlicher Abgleich: Sobald ein Tonhöhen-Layer aktiv ist, wird die Originalstimme um den
// PSOLA-Vorlauf (ca. 32 ms) verzögert; Reverse PRE verzögert um seine Länge (nur solange aktiv).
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
// Tonhöhenerkennung (YIN, 2x dezimiert) mit Sprungschutz gegen Oktavfehler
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
    void reset() { std::fill (ring.begin(), ring.end(), 0.0f); w = 0; hc = 0; dec = false; f0 = 0; conf = 0; voiced = false; stable = 0; jump = 0; unv = 0; aa.reset(); }

    inline void push (double x)
    {
        const double y = aa.process (x, 0);
        dec = ! dec;
        if (! dec) return;
        ring[(size_t) w] = (float) y; w = (w + 1) % W;
        if (++hc >= hop) { hc = 0; analyse(); guard(); }
    }

    double f0 = 0, conf = 0;
    bool voiced = false;

private:
    void guard()
    {
        if (! voiced) { if (++unv > 25) stable = 0; return; }
        unv = 0;
        if (stable <= 0) { stable = f0; return; }
        const double r = f0 / stable;
        if (r > 1.6 || r < 0.62)            // Oktav-/Quintsprung: erst nach 4 Bestätigungen übernehmen
        {
            if (++jump < 4) { f0 = stable; return; }
            jump = 0; stable = f0; return;
        }
        jump = 0; stable = f0;
    }
    void analyse()
    {
        double e = 0;
        for (int i = 0; i < W; ++i) { frame[(size_t) i] = ring[(size_t) ((w + i) % W)]; e += frame[(size_t) i] * (double) frame[(size_t) i]; }
        if (std::sqrt (e / W) < 0.003) { voiced = false; conf = 0; return; }
        const int len = W - tauMax - 1;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double s = 0; const float* a = frame.data(); const float* b = frame.data() + tau;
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
    double fs = 48000, dfs = 24000, stable = 0;
    Biquad aa;
    std::vector<float> ring, frame;
    std::vector<double> d;
    int W = 1024, w = 0, hc = 0, hop = 160, tauMin = 24, tauMax = 370, jump = 0, unv = 0;
    bool dec = false;
};

//==============================================================================
// PSOLA-Stimme mit Humanisierung; liest bei t - (base + delayMs)
class PsolaVoice
{
public:
    struct Cfg
    {
        double ratio = 1.0, rho = 1.0, delayMs = 0.0, smoothMs = 60.0, driftCents = 5.0, pan = 0.0;
        bool voicedOnly = true; uint32_t seed = 1;
        double vibRate = 0.0, vibCents = 0.0, jitter = 0.003, ampVarDb = 1.0, lpHz = 0.0, gainDb = 0.0, detuneCents = 0.0;
        double delayModMs = 0.0, delayModRate = 0.0;   // langsam wandernder Zeitversatz (Chor-Lockerheit)
    };

    void prepare (double sampleRate, const Cfg& c)
    {
        fs = sampleRate; cfg = c; rnd = Noise (c.seed * 2654435761u + 7u);
        extra = c.delayMs * 0.001 * fs;
        smoothC = timeCoef (c.smoothMs, fs); vC = timeCoef (25.0, fs);
        driftC = timeCoef (300.0, fs); ampC = timeCoef (500.0, fs);
        panL = std::cos ((c.pan + 1.0) * 0.25 * kPi); panR = std::sin ((c.pan + 1.0) * 0.25 * kPi);
        lpC = c.lpHz > 0 ? 1.0 - std::exp (-2.0 * kPi * c.lpHz / fs) : 1.0;
        gain = dbToGain (c.gainDb);
        vibPh = rnd.uni(); dmPh = rnd.uni();
        reset();
    }
    void reset()
    {
        for (auto& g : grains) g.on = false;
        fSm = 0; vEnv = 0; drift = driftTarget = 0; amp = ampTarget = 0; cnt = 0; next = -1; haveLast = false; lpZ = 0;
    }
    double panL = 0.707, panR = 0.707;

    inline double process (const History& h, const PitchTracker& pt, double base)
    {
        const long long t = h.now();
        if (pt.voiced) fSm = (fSm <= 0) ? pt.f0 : fSm + smoothC * (pt.f0 - fSm);
        vEnv += vC * ((pt.voiced ? 1.0 : 0.0) - vEnv);
        if (++cnt >= 1500) { cnt = 0; driftTarget = rnd.next() * cfg.driftCents; ampTarget = rnd.next() * cfg.ampVarDb; }
        drift += driftC * (driftTarget - drift);
        amp += ampC * (ampTarget - amp);
        vibPh += cfg.vibRate / fs; vibPh -= std::floor (vibPh);
        dmPh += cfg.delayModRate / fs; dmPh -= std::floor (dmPh);
        const double dm = cfg.delayModMs * 0.001 * fs * (0.5 + 0.5 * std::sin (2.0 * kPi * dmPh));

        if (next < 0) next = (double) t;
        if ((double) t >= next) spawn (t, pt, base + extra + dm);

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
        y *= (cfg.voicedOnly ? vEnv : (0.35 + 0.65 * vEnv)) * dbToGain (amp) * gain;
        lpZ += lpC * (y - lpZ);
        return lpZ;
    }

private:
    struct Grain { bool on = false, flat = false; double start = 0, len = 0, center = 0, gain = 0, spacing = 0; };

    void spawn (long long t, const PitchTracker& pt, double D)
    {
        const bool v = pt.voiced;
        double Pin = v ? fs / pt.f0 : (fSm > 0 ? fs / fSm : 0.008 * fs);
        Pin = std::clamp (Pin, fs / 1100.0, fs / 60.0);
        double Pout = Pin;
        if (v || fSm > 0)
        {
            const double vib = cfg.vibCents * std::sin (2.0 * kPi * vibPh);
            Pout = fs / ((fSm > 0 ? fSm : fs / Pin) * cfg.ratio * std::pow (2.0, (drift + vib + cfg.detuneCents) / 1200.0));
        }
        if (! v) Pout = Pin * (0.85 + 0.3 * rnd.uni());
        Pout *= 1.0 + cfg.jitter * rnd.next();

        // Lesemitte so, dass das Grain bei Abspielende kausal bleibt
        const double target = (double) t - D + Pin * cfg.rho;
        double readPos = target;
        if (v && haveLast && std::abs (target - lastRead) < 6.0 * Pin)
            readPos = lastRead + std::round ((target - lastRead) / Pin) * Pin;
        lastRead = readPos; haveLast = true;

        Grain* slot = &grains[0];
        for (auto& g : grains) if (! g.on) { slot = &g; break; }
        slot->on = true; slot->start = (double) t; slot->center = readPos; slot->spacing = Pout;
        if (cfg.ratio < 0.99 && v) { slot->flat = true; slot->len = Pout * 1.35; slot->gain = 1.0; }
        else { slot->flat = false; slot->len = 2.0 * Pin; slot->gain = std::clamp (2.0 * Pout / slot->len, 0.25, 1.5); }
        next += Pout;
        if (next < (double) t) next = (double) t + Pout;
    }

    double fs = 48000, extra = 0, smoothC = 0, vC = 0, driftC = 0, ampC = 0, lpC = 1, gain = 1;
    double fSm = 0, vEnv = 0, drift = 0, driftTarget = 0, amp = 0, ampTarget = 0, next = -1, lastRead = 0, vibPh = 0, lpZ = 0, dmPh = 0;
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

    inline void process (const History& h, const PitchTracker& pt, double base, double& outL, double& outR)
    {
        double l = 0, r = 0;
        for (auto& v : voices) { const double y = v->process (h, pt, base); l += y * v->panL; r += y * v->panR; }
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
// Pitch-Shifter (zwei gekreuzte Lesezeiger) – für Ghost Echo
class SimpleShifter
{
public:
    void prepare (double fs_, double ratio_) { fs = fs_; ratio = ratio_; win = 0.06 * fs; line.prepare ((int) (win * 2) + 16); ph = 0; }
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

//==============================================================================
// Rhythmic Gate: tempo-synchrones Gate (mono). Liefert den Gate-Faktor 0..1
class RhythmicGate
{
public:
    void prepare (double sampleRate) { fs = sampleRate; smC = timeCoef (2.5, fs); g = 0; }
    void reset() { g = 0; }
    inline double gain (double ppq, int div)
    {
        static const double steps[4] = { 1.0, 2.0, 4.0, 8.0 };        // 1/4, 1/8, 1/16, 1/32 pro Viertel
        const double s = ppq * steps[std::clamp (div, 0, 3)];
        const double ph = s - std::floor (s);
        g += smC * ((ph < 0.5 ? 1.0 : 0.0) - g);
        return g;
    }
    double level = 0;
private:
    double fs = 48000, smC = 0, g = 0;
};

//==============================================================================
// Telephone Throw: am Phrasenende wird das letzte Wort als Telefon-Echo (1/4) wiederholt
class TelephoneThrow
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        snapLen = (int) (0.45 * fs);
        recent.prepare ((int) (0.6 * fs));
        snap.assign ((size_t) snapLen, 0.0f);
        hp1.highPass (fs, 500); hp2.highPass (fs, 500); lp1.lowPass (fs, 3200); lp2.lowPass (fs, 3200); pk.peak (fs, 1600, 1.2, 5.0);
        envA = timeCoef (3.0, fs); envR = timeCoef (60.0, fs);
        reset();
    }
    void reset() { recent.reset(); std::fill (snap.begin(), snap.end(), 0.0f); env = 0; active = false; activeT = 0; playing = false; for (auto* f : { &hp1, &hp2, &lp1, &lp2, &pk }) f->reset(); }
    inline void process (double mono, double bpm, int div, double& outL, double& outR)
    {
        static const double q[3] = { 2.0, 1.0, 0.5 };   // 1/2, 1/4, 1/8
        recent.push (mono);
        const double s = std::abs (mono);
        env += (s > env ? envA : envR) * (s - env);
        const double lv = gainToDb (env);
        if (! active && lv > -38.0) { active = true; activeT = 0; }
        if (active)
        {
            activeT += 1.0 / fs;
            if (lv < -46.0)
            {
                active = false;
                if (activeT > 0.3)
                {   // Phrase zu Ende: letztes Wort einfangen (ohne die letzten 60 ms Ausklang)
                    const int skip = (int) (0.06 * fs);
                    for (int i = 0; i < snapLen; ++i)
                    {
                        const double w = std::min (1.0, std::min (i, snapLen - 1 - i) / (0.01 * fs));
                        snap[(size_t) i] = (float) (recent.readInt (skip + snapLen - i) * w);
                    }
                    playing = true; pos = -(int) (0.08 * fs); echo = 0;
                }
            }
        }
        outL = outR = 0;
        if (playing)
        {
            const int period = (int) (std::clamp (q[std::clamp (div, 0, 2)] * 60.0 / std::clamp (bpm, 30.0, 300.0), 0.06, 4.0) * fs);
            if (pos >= 0 && pos < snapLen)
            {
                double y = snap[(size_t) pos];
                y = std::tanh (pk.process (lp2.process (lp1.process (hp2.process (hp1.process (y, 0), 0), 0), 0), 0) * 3.0) * 0.6;
                const double g = std::pow (0.6, echo);
                if (echo % 2 == 0) { outL = y * g; outR = y * g * 0.35; } else { outR = y * g; outL = y * g * 0.35; }
            }
            if (++pos >= period) { pos = 0; if (++echo >= 4) playing = false; }
        }
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    double fs = 48000, env = 0, envA = 0, envR = 0, activeT = 0;
    int snapLen = 0, pos = 0, echo = 0;
    bool active = false, playing = false;
    DelayLine recent;
    std::vector<float> snap;
    Biquad hp1, hp2, lp1, lp2, pk;
};

//==============================================================================
// Reverse Delay mit Geisterhall
//   POST: Segmente der Länge T laufen rückwärts nach dem Wort
//   PRE:  die kommende Phrase wird vorab eingefangen, verhallt und rückwärts so abgespielt,
//         dass sie genau zum Phrasenbeginn endet (Lookahead = 1,07 T + Fangzeit)
class ReverseFx
{
public:
    static constexpr int kSlots = 3;
    static double lengthSeconds (int div, double bpm)
    {
        static const double q[4] = { 4.0, 2.0, 1.0, 0.5 };   // 1 Takt, 1/2, 1/4, 1/8
        return std::clamp (q[std::clamp (div, 0, 3)] * 60.0 / std::clamp (bpm, 30.0, 300.0), 0.08, 4.0);
    }
    static double captureSeconds (double T) { return std::min (0.5, 0.5 * T); }
    static int preLookahead (double fs, int div, double bpm)
    {
        const double T = lengthSeconds (div, bpm);
        return (int) std::ceil ((1.07 * T + captureSeconds (T)) * fs) + 64;
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        line.prepare ((int) (8.5 * fs)); dr.prepare ((int) (0.03 * fs));
        hp.highPass (fs, 200); lp.lowPass (fs, 7000);
        ghost.prepare (fs); ghost.configureCustom (1.6, 5.0, 3500, 20, 0.75, 1.0, 1.5);
        const int maxLen = (int) (4.2 * fs);
        for (auto& s : slots)
        {
            s.render[0].assign ((size_t) maxLen, 0.0f); s.render[1].assign ((size_t) maxLen, 0.0f);
            s.snip.assign ((size_t) (0.55 * fs), 0.0f);
            s.rev.prepare (fs);
        }
        fAtt = timeCoef (1.0, fs); fRel = timeCoef (40.0, fs); sRel = timeCoef (300.0, fs);
        reset();
    }
    void reset()
    {
        line.reset(); dr.reset(); hp.reset(); lp.reset(); ghost.reset(); ph = 0; fb = 0;
        for (auto& s : slots) s.state = Idle;
        envF = envS = 0; lastOnset = -1000000000LL;
    }

    // (POST-Modus entfernt)
    inline void processPostUnused (double mono, int div, double bpm, double& outL, double& outR)
    {
        const double T = lengthSeconds (div, bpm) * fs;
        line.push (hp.process (mono, 0) + fb * 0.3);
        ph += 1.0 / T; ph -= std::floor (ph);
        const double p2 = std::fmod (ph + 0.5, 1.0);
        const double a = line.read (1.0 + 2.0 * ph * T), b = line.read (1.0 + 2.0 * p2 * T);
        const double wa = std::sin (kPi * ph), wb = std::sin (kPi * p2);
        const double y = lp.process (a * wa * wa + b * wb * wb, 0);
        fb = y;
        double rl = 0, rr = 0; ghost.process (y, y, 2, rl, rr, 1.0, 0.0);
        dr.push (y);
        outL = rl * 1.3; outR = rr * 1.3;   // nur die Hallfahne des Rückwärtssignals
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }

    // PRE: xNow = unverzögerter Eingang, L = Lookahead; Ausgabe passt zur um L verzögerten Stimme
    inline void processPre (long long t, double xNow, int L, int div, double bpm, double& outL, double& outR)
    {
        const double T = lengthSeconds (div, bpm);
        const int Tlen = (int) (T * fs), capN = (int) (captureSeconds (T) * fs);
        const double s = std::abs (xNow);
        envF += (s > envF ? fAtt : fRel) * (s - envF);
        envS += (s > envS ? fAtt * 0.05 : sRel) * (s - envS);
        const double lf = gainToDb (envF), ls = gainToDb (envS);

        if (L > 0 && lf > -42.0 && lf - ls > 8.0 && (double) (t - lastOnset) > 0.6 * T * fs)
            for (auto& sl : slots)
                if (sl.state == Idle)
                {
                    sl.state = Capturing; sl.onset = t; sl.i = 0; sl.len = Tlen; sl.cap = capN; sl.lookahead = L;
                    sl.rev.reset(); sl.rev.configureCustom (1.6, T * 1.2, 3500.0, 0.0, 0.75, 1.0, 1.5);
                    lastOnset = t;
                    break;
                }

        outL = outR = 0;
        for (auto& sl : slots)
        {
            switch (sl.state)
            {
                case Capturing:
                {
                    const double fadeK = sl.i > sl.cap - (int) (0.01 * fs) ? (sl.cap - sl.i) / (0.01 * fs) : 1.0;
                    sl.snip[(size_t) sl.i] = (float) (xNow * fadeK);
                    if (++sl.i >= sl.cap) { sl.state = Rendering; sl.i = 0; }
                    break;
                }
                case Rendering:
                    for (int k = 0; k < 16 && sl.i < sl.len; ++k, ++sl.i)
                    {
                        const double in = sl.i < sl.cap ? sl.snip[(size_t) sl.i] : 0.0;
                        double l = 0, r = 0; sl.rev.process (in, in, 2, l, r, 1.0, 0.0);
                        sl.render[0][(size_t) sl.i] = (float) (l * 1.6); sl.render[1][(size_t) sl.i] = (float) (r * 1.6);   // nur Hall, kein Original
                    }
                    if (sl.i >= sl.len)
                    {
                        // Anfangsstille des Halls abschneiden, damit der Rückwärts-Hall nahtlos ins Wort übergeht
                        float mx = 0.0f; for (int k = 0; k < sl.len; ++k) mx = std::max (mx, std::abs (sl.render[0][(size_t) k]));
                        sl.first = 0;
                        while (sl.first < sl.len - 1 && std::abs (sl.render[0][(size_t) sl.first]) < mx * 0.15f) ++sl.first;
                        sl.state = Waiting;
                    }
                    else if (t > sl.onset + sl.lookahead - sl.len) sl.state = Idle;    // zu spät (Tempo geändert)
                    break;
                case Waiting:
                {
                    // Ende des Rückwärts-Halls = Wortanfang (+ 15 ms Überblendung ins Wort)
                    const int playLen = sl.len - sl.first, overlap = (int) (0.03 * fs);
                    if (t >= sl.onset + sl.lookahead + overlap - playLen) { sl.state = Playing; sl.i = 0; }
                    break;
                }
                case Playing:
                {
                    const int playLen = sl.len - sl.first;
                    const int idx = sl.len - 1 - sl.i;
                    const double fin = std::min (1.0, sl.i / (0.15 * playLen));
                    const double fout = std::min (1.0, (playLen - sl.i) / (0.03 * fs));
                    const double g = fin * fout * 1.6;
                    outL += sl.render[0][(size_t) idx] * g; outR += sl.render[1][(size_t) idx] * g;
                    if (++sl.i >= playLen) sl.state = Idle;
                    break;
                }
                default: break;
            }
        }
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;

private:
    enum State { Idle, Capturing, Rendering, Waiting, Playing };
    struct Slot { State state = Idle; long long onset = 0; int i = 0, len = 0, cap = 0, lookahead = 0, first = 0; std::array<std::vector<float>, 2> render; std::vector<float> snip; FdnReverb rev; };
    double fs = 48000, ph = 0, fb = 0, envF = 0, envS = 0, fAtt = 0, fRel = 0, sRel = 0;
    long long lastOnset = 0;
    DelayLine line, dr; Biquad hp, lp; FdnReverb ghost;
    std::array<Slot, kSlots> slots;
};

//==============================================================================
// Granular Shimmer: funkelnde Körnchen aus der Stimme, eine Oktave höher, verstreut im Stereofeld
class GranularShimmer
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hp.highPass (fs, 1500); hp2.highPass (fs, 1500); lp.lowPass (fs, 12000);
        room.prepare (fs); room.configureCustom (1.2, 2.2, 9000, 20, 0.75, 1.0, 1.2);
        envA = timeCoef (20.0, fs); envR = timeCoef (400.0, fs);
        reset();
    }
    void reset() { for (auto& g : grains) g.on = false; hp.reset(); hp2.reset(); lp.reset(); room.reset(); env = 0; cnt = 0; }
    inline void process (const History& h, double mono, double& outL, double& outR)
    {
        const double s = std::abs (mono);
        env += (s > env ? envA : envR) * (s - env);
        if (--cnt <= 0)
        {
            cnt = (int) (fs / (25.0 + 20.0 * rnd.uni()));                      // ca. 25–45 Körner pro Sekunde
            for (auto& g : grains)
                if (! g.on)
                {
                    g.on = true; g.k = 0; g.len = (0.03 + 0.05 * rnd.uni()) * fs;
                    g.rate = 2.0 * std::pow (2.0, (rnd.uni() < 0.2 ? 12.0 : 0.0) / 12.0);   // meist +12, selten +24
                    g.start = (double) h.now() - 4.0 - g.len * g.rate - rnd.uni() * 0.25 * fs;
                    const double pan = rnd.next();
                    g.pl = std::cos ((pan + 1) * 0.25 * kPi); g.pr = std::sin ((pan + 1) * 0.25 * kPi);
                    g.gain = 0.5 + 0.5 * rnd.uni();
                    break;
                }
        }
        double l = 0, r = 0;
        for (auto& g : grains)
        {
            if (! g.on) continue;
            if (g.k >= g.len) { g.on = false; continue; }
            const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * g.k / g.len);
            const double x = h.at (g.start + g.k * g.rate) * w * g.gain;
            l += x * g.pl; r += x * g.pr;
            g.k += 1.0;
        }
        const double gate = std::min (1.0, env * 12.0);
        l = lp.process (hp2.process (hp.process (l * gate, 0), 0), 0);
        r = lp.process (hp2.process (hp.process (r * gate, 1), 1), 1);
        double rl = 0, rr = 0; room.process (l, r, 2, rl, rr, 1.0, 0.0);
        outL = l * 0.9 + rl * 0.9; outR = r * 0.9 + rr * 0.9;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    struct Grain { bool on = false; double k = 0, len = 0, rate = 2, start = 0, pl = 0.7, pr = 0.7, gain = 1; };
    double fs = 48000, env = 0, envA = 0, envR = 0;
    int cnt = 0;
    std::array<Grain, 16> grains;
    Biquad hp, hp2, lp;
    FdnReverb room;
    Noise rnd { 2026u };
};

//==============================================================================
// Vinyl Ghost: leise, alte Schallplatten-Kopie, minimal später, breit, mit Leiern und Knistern
class VinylGhost
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& d : dl) d.prepare ((int) (0.09 * fs));
        hpL.highPass (fs, 300); hpR.highPass (fs, 300); lpL.lowPass (fs, 4200); lpR.lowPass (fs, 4200);
        crackLp.lowPass (fs, 6000);
        reset();
    }
    void reset() { for (auto& d : dl) d.reset(); hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset(); crackLp.reset(); p1 = p2 = 0; crack = 0; }
    inline void process (double mono, double& outL, double& outR)
    {
        dl[0].push (mono); dl[1].push (mono);
        p1 += 0.55 / fs; p2 += 7.3 / fs; p1 -= std::floor (p1); p2 -= std::floor (p2);
        const double wow = 0.0012 * fs * std::sin (2 * kPi * p1) + 0.00015 * fs * std::sin (2 * kPi * p2);
        double l = dl[0].read (0.040 * fs + wow), r = dl[1].read (0.055 * fs - wow);
        l = std::tanh (lpL.process (hpL.process (l, 0), 0) * 1.6) * 0.7;
        r = std::tanh (lpR.process (hpR.process (r, 0), 0) * 1.6) * 0.7;
        if (rnd.uni() < 12.0 / fs) crack = (rnd.next() > 0 ? 1.0 : -1.0) * (0.01 + 0.02 * rnd.uni());   // seltenes leises Knistern
        const double c = crackLp.process (crack, 0); crack *= 0.6;
        outL = l + c; outR = r - c * 0.7;
        level += 0.001 * (std::abs (outL) + std::abs (outR) - level);
    }
    double level = 0;
private:
    double fs = 48000, p1 = 0, p2 = 0, crack = 0;
    std::array<DelayLine, 2> dl;
    Biquad hpL, hpR, lpL, lpR, crackLp;
    Noise rnd { 4711u };
};

//==============================================================================
enum CreativeFx { cfOctave = 0, cfDouble, cfChoir, cfStadium, cfMonster, cfGrowl, cfVelvet, cfVinyl, cfShimmer, cfGate, cfThrow, cfReverse, cfCount };

struct CreativeParams
{
    std::array<float, cfCount> level {};
    std::array<bool, cfCount> solo {};   // Solo: Originalstimme stumm, nur gesolote Effekte hörbar
    int reverseDiv = 1, gateDiv = 2, throwDiv = 1;
    double bpm = 120, ppq = 0;       // ppq: Position am Blockanfang (Viertelnoten)
};

struct CreativeMeters { std::array<float, cfCount> level {}; float pitch = 0; bool voiced = false; };

class CreativeRack
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        psolaBase = (int) (0.032 * fs);
        hist.prepare ((int) (6.0 * fs));
        tracker.prepare (fs);
        for (auto& l : look) l.prepare ((int) (5.0 * fs));
        gate.prepare (fs); tthrow.prepare (fs); reverse.prepare (fs); shimmer.prepare (fs); vinyl.prepare (fs);
        velvetEnvFastA = timeCoef (5.0, fs); velvetEnvFastR = timeCoef (300.0, fs); velvetEnvSlowA = timeCoef (150.0, fs); velvetEnvSlowR = timeCoef (550.0, fs);
        growlHP.highPass (fs, 120); growlLP.lowPass (fs, 3000); growlPk.peak (fs, 850, 1.0, 5.0);
        Noise r (777u);

        { VoiceLayer::Setup s; s.hp = 120; s.lp = 2600; s.gain = 1.3;
          PsolaVoice::Cfg a; a.ratio = 0.5; a.rho = 0.93; a.delayMs = 0; a.smoothMs = 18; a.driftCents = 4; a.pan = -1.0; a.seed = 11; a.jitter = 0.004; a.ampVarDb = 1.0;
          a.detuneCents = -6;
          PsolaVoice::Cfg b = a; b.delayMs = 9; b.pan = 1.0; b.seed = 12; b.rho = 0.97; b.detuneCents = 6; b.driftCents = 6;
          s.voices = { a, b };
          octave.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 100; s.lp = 12000; s.gain = 1.0;
          const double dl[3] = { 12, 22, 30 }, pans[3] = { -0.85, 0.85, -0.25 }, rho[3] = { 0.98, 1.02, 1.0 }, lp[3] = { 9000, 7500, 0 };
          for (int i = 0; i < 3; ++i)
          { PsolaVoice::Cfg c; c.ratio = 1.0; c.rho = rho[i]; c.delayMs = dl[i]; c.smoothMs = 35; c.driftCents = 7; c.pan = pans[i]; c.voicedOnly = false;
            c.seed = (uint32_t) (31 + i); c.jitter = 0.003; c.ampVarDb = 1.5; c.lpHz = lp[i]; s.voices.push_back (c); }
          doubles.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 300; s.lp = 10000; s.gain = 1.35; s.useRoom = true; s.roomSize = 0.9; s.roomRt = 1.4; s.roomDamp = 6500; s.roomPre = 10; s.roomWet = 0.5;
          Noise cr (999u);
          for (int i = 0; i < 10; ++i)
          { PsolaVoice::Cfg c; c.ratio = 2.0; c.rho = 1.04 + 0.28 * cr.uni(); c.delayMs = 4.0 + 14.0 * cr.uni(); c.smoothMs = 70.0 + 40.0 * cr.uni();
            c.driftCents = 9; c.pan = -1.0 + 2.0 * i / 9.0; c.seed = (uint32_t) (21 + i);
            c.vibRate = 4.3 + 1.6 * cr.uni(); c.vibCents = 4.0 + 6.0 * cr.uni(); c.jitter = 0.005; c.ampVarDb = 3.5;
            c.lpHz = 5500.0 + 5000.0 * cr.uni(); c.detuneCents = (cr.uni() - 0.5) * 36.0;          // ±18 Cent Streuung
            c.delayModMs = 10.0 + 12.0 * cr.uni(); c.delayModRate = 0.08 + 0.15 * cr.uni();      // Timing „atmet“ pro Kind
            s.voices.push_back (c); }
          choir.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 160; s.lp = 8000; s.gain = 1.4; s.useRoom = true; s.roomSize = 1.7; s.roomRt = 3.4; s.roomDamp = 3800; s.roomPre = 45; s.roomWet = 0.85; s.dry = 0.6;
          for (int i = 0; i < 16; ++i)
          { const bool low = i % 4 == 2, high = (i == 5 || i == 10 || i == 15);
            PsolaVoice::Cfg c; c.ratio = high ? 2.0 : (low ? 0.5 : 1.0);
            c.rho = high ? 1.12 : (low ? 0.9 + 0.1 * r.uni() : 0.85 + 0.3 * r.uni());
            c.delayMs = 10.0 + 40.0 * r.uni(); c.smoothMs = 50.0 + 60.0 * r.uni(); c.driftCents = 16; c.pan = (i / 15.0) * 2.0 - 1.0; c.seed = (uint32_t) (101 + i);
            c.vibRate = 4.0 + 2.0 * r.uni(); c.vibCents = 6.0 + 12.0 * r.uni(); c.jitter = 0.006; c.ampVarDb = 3.0; c.lpHz = 4000.0 + 5000.0 * r.uni();
            c.gainDb = high ? -7.0 : 0.0;                                   // hohe Oktaven nur dezent
            s.voices.push_back (c); }
          stadium.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 90; s.lp = 9000; s.gain = 1.2;
          PsolaVoice::Cfg a; a.ratio = std::pow (2.0, -3.0 / 12.0); a.rho = 0.96; a.delayMs = 0; a.smoothMs = 25; a.driftCents = 4; a.pan = -0.95; a.seed = 51; a.voicedOnly = false;
          PsolaVoice::Cfg b = a; b.ratio = std::pow (2.0, -6.0 / 12.0); b.rho = 0.92; b.delayMs = 2; b.pan = 0.95; b.seed = 52;
          s.voices = { a, b };
          monster.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 70; s.lp = 6000; s.gain = 1.2;
          PsolaVoice::Cfg a; a.ratio = 0.5; a.rho = 0.85; a.delayMs = 0; a.smoothMs = 20; a.driftCents = 10; a.pan = -0.3; a.seed = 61; a.jitter = 0.012; a.ampVarDb = 2.0;
          PsolaVoice::Cfg b = a; b.pan = 0.3; b.seed = 62; b.detuneCents = 15; b.delayMs = 2;
          s.voices = { a, b };
          growl.prepare (fs, s); }

        // VELVET PAD: warmes, edles Pad aus der Stimme – Unisono-Ensemble (±Cent), Oktave tiefer, zarte Oktave höher,
        // Formanten etwas dunkler, eigener Raum; Tonhöhe folgt schnell (40 ms), damit nichts verschmiert
        { VoiceLayer::Setup s; s.hp = 110; s.lp = 4200; s.gain = 1.5; s.useRoom = true; s.roomSize = 1.3; s.roomRt = 2.2; s.roomDamp = 4500; s.roomPre = 30; s.roomWet = 0.55; s.dry = 0.8;
          struct V { double ratio, rho, det, pan, gainDb, delayMs; };
          const V vs[6] = { { 1.0, 0.90, -11, -0.9, 0, 6 }, { 1.0, 0.92, 9, 0.9, 0, 12 }, { 1.0, 0.88, -4, -0.4, -2, 18 },
                            { 1.0, 0.91, 5, 0.4, -2, 9 }, { 0.5, 0.90, 0, 0.0, -3, 4 }, { 2.0, 0.95, 3, 0.0, -14, 10 } };
          for (int i = 0; i < 6; ++i)
          { PsolaVoice::Cfg c; c.ratio = vs[i].ratio; c.rho = vs[i].rho; c.detuneCents = vs[i].det; c.pan = vs[i].pan; c.gainDb = vs[i].gainDb; c.delayMs = vs[i].delayMs;
            c.smoothMs = 40; c.driftCents = 6; c.seed = (uint32_t) (301 + i); c.vibRate = 0.3 + 0.2 * i; c.vibCents = 6; c.jitter = 0.002; c.ampVarDb = 1.0; c.lpHz = 3500;
            s.voices.push_back (c); }
          velvet.prepare (fs, s); }

        smC = timeCoef (25.0, fs);
        reset();
    }

    void reset()
    {
        hist.reset(); tracker.reset(); for (auto& l : look) l.reset();
        octave.reset(); doubles.reset(); choir.reset(); stadium.reset(); monster.reset(); growl.reset();
        gate.reset(); tthrow.reset(); reverse.reset(); shimmer.reset(); vinyl.reset(); velvet.reset(); vfE = vsE = 0;
        growlHP.reset(); growlLP.reset(); growlPk.reset();
        lv.fill (0.0); L = 0; t = 0; ppq = 0; lastBlockPpq = -1;
    }

    void setParams (const CreativeParams& p)
    {
        prm = p;
        if (p.ppq != lastBlockPpq) { ppq = p.ppq; lastBlockPpq = p.ppq; }
    }

    bool pitchLayersOn() const
    {
        for (int i : { (int) cfOctave, (int) cfDouble, (int) cfChoir, (int) cfStadium, (int) cfMonster, (int) cfGrowl, (int) cfVelvet })
            if (prm.level[(size_t) i] > 0.005f) return true;
        return false;
    }
    int requiredLookahead() const
    {
        int need = pitchLayersOn() ? psolaBase : 0;
        if (prm.level[cfReverse] > 0.005f) need = std::max (need, ReverseFx::preLookahead (fs, prm.reverseDiv, prm.bpm));
        return need;
    }
    int currentLookahead() const { return L; }

    inline void process (double& l, double& r, int numCh)
    {
        const int req = requiredLookahead();
        if (req != L && (req == 0 || L == 0 || std::abs (req - L) > (int) (0.01 * fs))) L = req;

        const double xMono = numCh > 1 ? 0.5 * (l + r) : l;
        look[0].push (l); look[1].push (r);
        const double dl = L > 0 ? look[0].readInt (L) : l, dr = L > 0 ? look[1].readInt (L) : r;
        const double dMono = numCh > 1 ? 0.5 * (dl + dr) : dl;
        ppq += prm.bpm / 60.0 / fs;

        bool any = false;
        for (int i = 0; i < cfCount; ++i) { lv[(size_t) i] += smC * (prm.level[(size_t) i] - lv[(size_t) i]); if (lv[(size_t) i] > 1e-4) any = true; }

        hist.push (xMono);   // unverzögert: PSOLA liest bei t - L - delay -> genau auf der verzögerten Stimme
        auto on = [this] (int i) { return lv[(size_t) i] > 1e-4; };
        const bool pitch = on (cfOctave) || on (cfDouble) || on (cfChoir) || on (cfStadium) || on (cfMonster) || on (cfGrowl) || on (cfVelvet);
        if (pitch) tracker.push (hist.at ((double) hist.now() - 1.0 - std::max (0.0, L - 0.021 * fs)));   // Tonhöhe dort messen, wo gelesen wird
        ++t;

        bool anySolo = false;
        for (bool sv : prm.solo) anySolo = anySolo || sv;
        if (! any) { l = anySolo ? 0.0 : dl; if (numCh > 1) r = anySolo ? 0.0 : dr; return; }

        auto gainF = [] (double v) { return 2.0 * v * v; };
        double addL = 0, addR = 0, soloL = 0, soloR = 0, a, b;
        int cur = 0;
        auto gain = [&] (double v) { return gainF (v); };
        auto acc = [&] (int i, double x, double y) { addL += x; addR += y; if (prm.solo[(size_t) i]) { soloL += x; soloR += y; } };
        (void) cur;
        const double base = (double) L;
        if (on (cfOctave))
        {
            octave.process (hist, tracker, base, a, b);
            const double mid = 0.5 * (a + b), side = 0.5 * (a - b) * 2.2;     // extra breit
            acc (cfOctave, (mid * 0.8 + side) * gain (lv[cfOctave]), (mid * 0.8 - side) * gain (lv[cfOctave]));
        }
        if (on (cfDouble))  { doubles.process (hist, tracker, base, a, b); acc (cfDouble, a * gain (lv[cfDouble]), b * gain (lv[cfDouble])); }
        if (on (cfChoir))   { choir.process (hist, tracker, base, a, b);   acc (cfChoir, a * gain (lv[cfChoir]), b * gain (lv[cfChoir])); }
        if (on (cfStadium)) { stadium.process (hist, tracker, base, a, b); acc (cfStadium, a * gain (lv[cfStadium]), b * gain (lv[cfStadium])); }
        if (on (cfMonster)) { monster.process (hist, tracker, base, a, b); acc (cfMonster, a * gain (lv[cfMonster]), b * gain (lv[cfMonster])); }
        if (on (cfGrowl))
        {
            growl.process (hist, tracker, base, a, b);
            a = growlPk.process (growlLP.process (growlHP.process (std::tanh (a * 6.0) * 0.35, 0), 0), 0);
            b = growlPk.process (growlLP.process (growlHP.process (std::tanh (b * 6.0) * 0.35, 1), 1), 1);
            acc (cfGrowl, a * gain (lv[cfGrowl]), b * gain (lv[cfGrowl]));
        }
        if (on (cfVelvet))
        {
            velvet.process (hist, tracker, base, a, b);
            // weiche Einsätze, getragene Enden: langsame vs. schnelle Hüllkurve
            const double s = std::abs (dMono);
            vfE += (s > vfE ? velvetEnvFastA : velvetEnvFastR) * (s - vfE);
            vsE += (s > vsE ? velvetEnvSlowA : velvetEnvSlowR) * (s - vsE);
            const double shape = std::clamp (vsE / (vfE + 1e-6), 0.0, 1.4);
            a = std::tanh (a * shape * 1.2) * 0.9; b = std::tanh (b * shape * 1.2) * 0.9;     // leichte Röhrenwärme
            acc (cfVelvet, a * gain (lv[cfVelvet]), b * gain (lv[cfVelvet]));
        }
        if (on (cfVinyl))   { vinyl.process (dMono, a, b);                        acc (cfVinyl, a * gain (lv[cfVinyl]), b * gain (lv[cfVinyl])); }
        if (on (cfShimmer)) { shimmer.process (hist, dMono, a, b);                acc (cfShimmer, a * gain (lv[cfShimmer]), b * gain (lv[cfShimmer])); }
        if (on (cfThrow))   { tthrow.process (dMono, prm.bpm, prm.throwDiv, a, b); acc (cfThrow, a * gain (lv[cfThrow]), b * gain (lv[cfThrow])); }
        if (on (cfReverse))
        {
            reverse.processPre (t, xMono, L, prm.reverseDiv, prm.bpm, a, b);
            acc (cfReverse, a * gain (lv[cfReverse]), b * gain (lv[cfReverse]));
        }

        // Rhythmic Gate wirkt auf die Stimme selbst: 100 % = nur noch das gegatete Signal
        double vl = dl, vr = dr;
        if (on (cfGate))
        {
            const double gg = gate.gain (ppq, prm.gateDiv);
            const double k = lv[cfGate];
            vl = dl * (1.0 - k + k * gg); vr = dr * (1.0 - k + k * gg);
            gate.level += 0.001 * (std::abs (vl) * (1.0 - gg) * k * 4.0 - gate.level);
            if (prm.solo[cfGate]) { soloL += dl * gg; soloR += dr * gg; }
        }
        if (anySolo) { l = soloL; if (numCh > 1) r = soloR; else l += soloR; return; }
        l = vl + addL;
        if (numCh > 1) r = vr + addR; else l += addR;
    }

    CreativeMeters meters() const
    {
        CreativeMeters c;
        c.level = { (float) octave.level, (float) doubles.level, (float) choir.level, (float) stadium.level, (float) monster.level, (float) growl.level,
                    (float) velvet.level, (float) vinyl.level, (float) shimmer.level, (float) gate.level, (float) tthrow.level, (float) reverse.level };
        c.pitch = (float) (tracker.voiced ? tracker.f0 : 0.0); c.voiced = tracker.voiced;
        return c;
    }

private:
    double fs = 48000, smC = 0.001, ppq = 0, lastBlockPpq = -1;
    int psolaBase = 2500, L = 0;
    long long t = 0;
    CreativeParams prm;
    History hist;
    PitchTracker tracker;
    std::array<DelayLine, 2> look;
    VoiceLayer octave, doubles, choir, stadium, monster, growl, velvet;
    double vfE = 0, vsE = 0, velvetEnvFastA = 0, velvetEnvFastR = 0, velvetEnvSlowA = 0, velvetEnvSlowR = 0;
    RhythmicGate gate; TelephoneThrow tthrow; ReverseFx reverse; GranularShimmer shimmer; VinylGhost vinyl;
    Biquad growlHP, growlLP, growlPk;
    std::array<double, cfCount> lv {};
};

} // namespace km
