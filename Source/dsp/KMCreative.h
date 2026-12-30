// KieseMusic Vocal Push – CREATIVE v6: ergänzende Layer-Effekte (Basis-Samplerate)
//   WARM OCTAVE (Mono/Wide) · DOUBLE TRACKS · KINDERCHOR (Oktavgrenze) · STADIUM CHANT · MONSTER GANG
//   VINYL GHOST · RHYTHMIC GATE · GLIDE REVERB · REVERSE HALL · PITCHDOWN (Main/Dub)
// Zeitlicher Abgleich: Sobald ein Tonhöhen-Layer aktiv ist, wird die Originalstimme um den
// PSOLA-Vorlauf (ca. 32 ms) verzögert; Reverse PRE verzögert um seine Länge (nur solange aktiv).
#pragma once
#include <cstring>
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
    // v8: volle Auflösung (bis 48 kHz ohne Dezimierung), Oktav-/Unteroktav-Prüfung, Entscheidung mit Blick
    // in die Zukunft (Median über 7 Analysen, ±20 ms) und Vertrauenswert für weiches Ausblenden bei Unsicherheit
    static constexpr int kFrames = 7;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        D = std::max (1, (int) std::lround (fs / 48000.0));
        dfs = fs / D;
        aa.lowPass (fs, std::min (5000.0, 0.2 * fs));
        W = 1024; while (W < (int) (dfs / 60.0) * 2 + 64) W <<= 1;
        ring.assign ((size_t) W, 0.0f); frame.assign ((size_t) W, 0.0f);
        tauMax = (int) (dfs / 65.0); tauMin = std::max (2, (int) (dfs / 1000.0));
        d.assign ((size_t) tauMax + 4, 0.0);
        hop = std::max (64, (int) (dfs / 150.0));
        reset();
    }
    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f); w = 0; hc = 0; dc = 0; f0 = 0; conf = 0; trust = 0; voiced = false;
        stable = 0; jump = 0; unv = 0; held = 0; lastGood = 0; aa.reset();
        for (auto& r : raw) r = Raw();
        rp = 0;
    }
    // Wie weit die Analyse dem Entscheidungszeitpunkt vorauslaufen muss (Samples bei fs)
    int lookaheadSamples() const { return (W / 2 + (kFrames / 2) * hop) * D + 32; }

    inline void push (double x)
    {
        const double y = aa.process (x, 0);
        if (++dc < D) return;
        dc = 0;
        ring[(size_t) w] = (float) y; w = (w + 1) % W;
        if (++hc >= hop) { hc = 0; raw[(size_t) rp] = analyse(); rp = (rp + 1) % kFrames; decide(); }
    }

    double f0 = 0, conf = 0, trust = 0;
    bool voiced = false;

private:
    struct Raw { double f = 0, c = 0; bool v = false; };

    void decide()
    {
        // Median (log) über alle stimmhaften Analysen im Fenster
        std::array<double, kFrames> lf {}; int nv = 0;
        for (const auto& r : raw) if (r.v && nv < kFrames) lf[(size_t) nv++] = std::log2 (r.f);
        const Raw& cen = raw[(size_t) ((rp + kFrames / 2) % kFrames)];   // mittlere = Entscheidungszeitpunkt
        if (nv < 3)
        {
            // kurze Lücke: letzten sicheren Ton halten und Layer leiser machen, sonst stimmlos
            if (voiced && nv > 0 && held < 6) { ++held; f0 = lastGood; trust = 0.15; return; }
            voiced = false; trust = 0; held = 0;
            if (++unv > 25) stable = 0;
            return;
        }
        std::sort (lf.begin(), lf.begin() + nv);
        const double med = nv % 2 ? lf[(size_t) nv / 2] : 0.5 * (lf[(size_t) nv / 2 - 1] + lf[(size_t) nv / 2]);
        double f, tr;
        if (cen.v && std::abs (std::log2 (cen.f) - med) * 12.0 < 1.5) { f = cen.f; tr = cen.c > 0.8 ? 1.0 : 0.7; }
        else { f = std::pow (2.0, med); tr = 0.5; }                         // Ausreißer -> Median

        // Oktavsprünge gegenüber dem stabilen Ton erst nach Bestätigung übernehmen
        if (stable > 0)
        {
            const double r = f / stable;
            if (r > 1.6 || r < 0.62) { if (++jump < 3) { f = stable; tr = std::min (tr, 0.4); } else { jump = 0; } }
            else jump = 0;
        }
        stable = f; unv = 0; held = 0;
        f0 = f; lastGood = f; voiced = true; trust = tr; conf = cen.c;
    }

    Raw analyse()
    {
        Raw out;
        double e = 0;
        for (int i = 0; i < W; ++i) { frame[(size_t) i] = ring[(size_t) ((w + i) % W)]; e += frame[(size_t) i] * (double) frame[(size_t) i]; }
        if (std::sqrt (e / W) < 0.003) return out;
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
            int g = tauMin;
            for (int tau = tauMin; tau < tauMax; ++tau) if (d[(size_t) tau] < d[(size_t) g]) g = tau;
            if (d[(size_t) g] > 0.35) return out;
            best = g;   // erste Senke, die fast so tief ist wie das globale Minimum (gegen Unteroktav-Fehler)
            for (int tau = tauMin + 1; tau < g; ++tau)
                if (d[(size_t) tau] < d[(size_t) tau - 1] && d[(size_t) tau] <= d[(size_t) tau + 1]
                    && d[(size_t) tau] < std::max (0.4, d[(size_t) g] + 0.08) && dfs / tau < 1000.0) { best = tau; break; }
        }
        // Sehr tief (< 120 Hz) bei rauer Stimme / Fry: gibt es eine brauchbare Senke im Gesangsbereich (150-900 Hz)?
        // Dann ist das der gesungene Ton, die tiefe Periodizität nur Rauheit.
        bool rough = false;
        if (dfs / best < 120.0)
        {
            int m = -1;
            for (int j = std::max (tauMin + 1, (int) (dfs / 900.0)); j <= std::min (tauMax - 2, (int) (dfs / 150.0)); ++j)
                if (d[(size_t) j] < d[(size_t) j - 1] && d[(size_t) j] <= d[(size_t) j + 1] && d[(size_t) j] < 0.55 && (m < 0 || d[(size_t) j] < d[(size_t) m])) m = j;
            if (m > 0) { best = m; rough = true; }
        }
        // Oktavfehler nach oben (starke 2. Harmonische): ist die doppelte Periode deutlich sauberer, nimm sie
        for (int k = 0; k < 2; ++k)
        {
            const int t2 = best * 2;
            if (t2 + 2 >= tauMax) break;
            int m2 = t2; for (int j = t2 - 2; j <= t2 + 2; ++j) if (d[(size_t) j] < d[(size_t) m2]) m2 = j;
            if (d[(size_t) m2] < d[(size_t) best] * 0.65 && d[(size_t) best] > 0.02) best = m2; else break;
        }
        // Raue Stimme / Fry: weit unter dem stabilen Ton -> Senke nahe der erwarteten Periode bevorzugen
        if (stable > 0 && dfs / best < stable / 2.6)
        {
            const int ex = (int) (dfs / stable);
            int m = -1;
            for (int j = std::max (tauMin, (int) (ex * 0.75)); j <= std::min (tauMax - 1, (int) (ex * 1.3)); ++j)
                if (m < 0 || d[(size_t) j] < d[(size_t) m]) m = j;
            if (m > 0 && d[(size_t) m] < 0.6) best = m;
        }
        double tauF = best;
        if (best > 1 && best < tauMax)
        {
            const double s0 = d[(size_t) best - 1], s1 = d[(size_t) best], s2 = d[(size_t) best + 1], den = s0 - 2 * s1 + s2;
            if (std::abs (den) > 1e-12) tauF += 0.5 * (s0 - s2) / den;
        }
        out.c = 1.0 - d[(size_t) best];
        out.f = dfs / tauF;
        out.v = out.c > (rough ? 0.45 : 0.6) && out.f > 60.0 && out.f < 1100.0;
        return out;
    }

    double fs = 48000, dfs = 48000, stable = 0, lastGood = 0;
    Biquad aa;
    std::vector<float> ring, frame;
    std::vector<double> d;
    std::array<Raw, kFrames> raw {};
    int D = 1, W = 2048, w = 0, hc = 0, dc = 0, hop = 320, tauMin = 48, tauMax = 738, jump = 0, unv = 0, held = 0, rp = 0;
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

    void setPitch (double ratio, double rho) { cfg.ratio = ratio; cfg.rho = rho; }
    void prepare (double sampleRate, const Cfg& c)
    {
        fs = sampleRate; cfg = c; rnd = Noise (c.seed * 2654435761u + 7u);
        extra = c.delayMs * 0.001 * fs;
        smoothC = timeCoef (c.smoothMs, fs); vC = timeCoef (25.0, fs); tC = timeCoef (20.0, fs);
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
        fSm = 0; vEnv = 0; tEnv = 1; drift = driftTarget = 0; amp = ampTarget = 0; cnt = 0; next = -1; haveLast = false; lpZ = 0;
    }
    double panL = 0.707, panR = 0.707;

    inline double process (const History& h, const PitchTracker& pt, double base)
    {
        const long long t = h.now();
        if (pt.voiced) fSm = (fSm <= 0) ? pt.f0 : fSm + smoothC * (pt.f0 - fSm);
        vEnv += vC * ((pt.voiced ? 1.0 : 0.0) - vEnv);
        tEnv += tC * ((pt.voiced ? pt.trust : 1.0) - tEnv);          // unsicher erkannt -> Layer kurz leiser statt Glitch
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
        y *= (cfg.voicedOnly ? vEnv : (0.35 + 0.65 * vEnv)) * (0.25 + 0.75 * tEnv) * dbToGain (amp) * gain;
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
    double tC = 0, tEnv = 1;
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
    void setVoicePitch (int i, double ratio, double rho) { if (i >= 0 && i < (int) voices.size()) voices[(size_t) i]->setPitch (ratio, rho); }
    void prepare (double sampleRate, const Setup& s)
    {
        fs = sampleRate; setup = s; voices.clear(); group.clear();
        for (auto& c : s.voices) { auto v = std::make_unique<PsolaVoice>(); v->prepare (fs, c); voices.push_back (std::move (v)); group.push_back (c.ratio < 0.75 ? 1 : (c.ratio > 1.5 ? 2 : 0)); }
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
        for (size_t i = 0; i < voices.size(); ++i) { auto& v = voices[i]; const double y = v->process (h, pt, base) * groupGain[(size_t) group[i]]; l += y * v->panL; r += y * v->panR; }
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
    // Lautstärke je Gruppe: 0 = gleiche Lage, 1 = Oktave tiefer, 2 = Oktave höher
    void setGroupGains (double same, double low, double high) { groupGain = { same, low, high }; }
private:
    double fs = 48000, norm = 1;
    Setup setup;
    std::vector<std::unique_ptr<PsolaVoice>> voices;
    std::vector<int> group; std::array<double, 3> groupGain { 1.0, 1.0, 1.0 };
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
// GLIDE REVERB: sehr weiter Hall, dessen Ausklang im Pitch nach unten gleitet ("fallende Sterne").
// Granulare Hallwolke: jedes Korn liest die Stimme von vor "Alter a" Sekunden und spielt sie mit der Tonhöhe
// der Glide-Kurve p(a) ab – je älter der Hall, desto tiefer, leiser und dunkler. Danach glättet ein FDN.
class GlideVerb
{
public:
    static constexpr int G = 40;
    struct Shape { double len = 4.0, depth = 7.0, start = 1.0, tempo = 2.0; };   // Sekunden / Halbtöne

    static Shape shapeFrom (double len, double depth, double startFrac, double tempoFrac)
    {
        Shape s; s.len = std::clamp (len, 0.3, 12.0); s.depth = std::clamp (depth, 0.0, 12.0);
        s.start = std::clamp (startFrac, 0.0, 1.0) * s.len;
        s.tempo = std::clamp (tempoFrac, 0.0, 1.0) * (s.len - s.start);
        return s;
    }
    static double semisAt (const Shape& s, double age)
    {
        if (age <= s.start) return 0.0;
        if (s.tempo < 1e-3) return -s.depth;
        return -s.depth * std::min (1.0, (age - s.start) / s.tempo);
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hist.prepare ((int) (13.0 * fs));
        gd = (int) (0.18 * fs);
        inHp.highPass (fs, 30);
        lc = hc = -1; setCuts (180.0, 12000.0);
        fdn.prepare (fs); pre.prepare (fs);
        // Vor-Hall: die Körner lesen nur bereits verhallten Klang -> keine erkennbaren Original-Echos
        pre.configureCustom (1.7, 1.6, 6500.0, 12.0, 0.78, 1.4, 0.8);
        reset();
    }
    void reset()
    {
        hist.reset(); inHp.reset(); fdn.reset(); pre.reset(); outHp.reset(); outLp.reset();
        for (int i = 0; i < G; ++i) { grains[(size_t) i] = Grain(); grains[(size_t) i].pos = -(int) (rng.uni() * gd); }
        level = 0; lastLen = -1;
    }

    inline void process (double mono, const Shape& sh, double& outL, double& outR)
    {
        double pl = 0, pr = 0;
        const double xin = inHp.process (mono, 0);
        pre.process (xin, xin, 1, pl, pr, 1.0, 0.0);
        hist.push (pl);
        if (std::abs (sh.len - lastLen) > 0.05) { fdn.configureCustom (1.7, std::clamp (sh.len * 0.6, 0.8, 6.0), 5000.0, 0.0, 0.8, 1.5, 0.9); lastLen = sh.len; }
        const double now = (double) hist.now();
        double cl = 0, cr = 0;
        for (auto& g : grains)
        {
            if (g.pos < 0) { ++g.pos; continue; }
            if (g.pos == 0) spawn (g, sh, now);
            const double w = std::sin (kPi * (g.pos + 0.5) / gd);
            const double x = hist.at (g.src);
            g.lp += g.lpC * (x - g.lp);
            const double v = g.lp * w * w * g.amp;
            cl += v * g.pl; cr += v * g.pr;
            g.src += g.speed;
            if (++g.pos >= gd) g.pos = 0;
        }
        cl *= 0.3; cr *= 0.3;
        double fl = 0, fr = 0;
        fdn.process (cl, cr, 2, fl, fr, 1.0, 0.0);
        // fast nur die lange, dichte Hallfahne – die Kornwolke selbst nur dezent
        outL = outLp.process (outHp.process (cl * 0.5 + fl * kOut, 0), 0);
        outR = outLp.process (outHp.process (cr * 0.5 + fr * kOut, 1), 1);
        level += 0.001 * (std::abs (outL) - level);
    }
    // Low Cut / High Cut des Effekts (Schieber in der Grafik)
    void setCuts (double lowCut, double highCut)
    {
        if (std::abs (lowCut - lc) > 0.5) { lc = lowCut; outHp.highPass (fs, std::clamp (lc, 20.0, 0.45 * fs)); }
        if (std::abs (highCut - hc) > 1.0) { hc = highCut; outLp.lowPass (fs, std::clamp (hc, 60.0, 0.45 * fs)); }
    }
    double level = 0;

private:
    struct Grain { int pos = 0; double src = 0, speed = 1, amp = 0, pl = 0.7, pr = 0.7, lp = 0, lpC = 1; };

    void spawn (Grain& g, const Shape& sh, double now)
    {
        // Alter: gleichmäßig über die Halllänge, Lautstärke fällt exponentiell (-60 dB am Ende)
        const double age = 0.02 + rng.uni() * (sh.len - 0.02);
        g.speed = std::pow (2.0, semisAt (sh, age) / 12.0);
        g.amp = std::exp (-6.9 * age / sh.len) * (0.8 + 0.4 * rng.uni());
        g.src = now - age * fs - gd * g.speed - 4.0;
        const double pan = rng.uni();
        g.pl = std::cos (pan * kPi * 0.5); g.pr = std::sin (pan * kPi * 0.5);
        const double fc = 9000.0 * (1.0 - 0.82 * age / sh.len);
        g.lpC = 1.0 - std::exp (-2.0 * kPi * fc / fs);
    }

    double fs = 48000, lastLen = -1;
    int gd = 4320;
    History hist;
    Biquad inHp, outHp, outLp;
    double lc = -1, hc = -1;
    FdnReverb fdn, pre;
    static constexpr double kOut = 4.0;
    std::array<Grain, G> grains {};
    Noise rng { 1234u };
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
    static constexpr double kSkipSec = 0.045;       // Anfang der Silbe auslassen (Drifts/Einschwingen)
    static int preLookahead (double fs, int div, double bpm)
    {
        const double T = lengthSeconds (div, bpm);
        return (int) std::ceil ((1.07 * T + captureSeconds (T) + kSkipSec) * fs) + 64;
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
        loDet.lowPass (fs, 1500); hiDet.highPass (fs, 3000); bandA = timeCoef (2.0, fs); bandR = timeCoef (40.0, fs);
        iAtt = timeCoef (0.5, fs); iRel = timeCoef (8.0, fs);
        for (auto& s : slots) s.pend.assign ((size_t) (kSkipSec * fs) + 8, -120.0f);
        reset();
    }
    void reset()
    {
        line.reset(); dr.reset(); hp.reset(); lp.reset(); ghost.reset(); ph = 0; fb = 0;
        for (auto& s : slots) s.state = Idle;
        envF = envS = envI = 0; lastOnset = -1000000000LL; loE = hiE = 0; loDet.reset(); hiDet.reset();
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
        const double lo = std::abs (loDet.process (xNow, 0)), hi = std::abs (hiDet.process (xNow, 0));
        loE += (lo > loE ? bandA : bandR) * (lo - loE); hiE += (hi > hiE ? bandA : bandR) * (hi - hiE);
        envI += (s > envI ? iAtt : iRel) * (s - envI);
        const double li = gainToDb (envI);
        const int skipN = (int) (kSkipSec * fs), checkN = (int) (0.025 * fs);

        if (L > 0 && lf > -42.0 && lf - ls > 8.0 && (double) (t - lastOnset) > 0.6 * T * fs)
            for (auto& sl : slots)
                if (sl.state == Idle)
                {
                    sl.state = Pending; sl.onset = t; sl.i = 0; sl.len = Tlen; sl.cap = capN; sl.lookahead = L; sl.votes = 0; sl.sustain = 0;
                    sl.rev.reset(); sl.rev.configureCustom (1.6, T * 1.2, 3500.0, 0.0, 0.75, 1.0, 1.5);
                    lastOnset = t;
                    break;
                }

        outL = outR = 0;
        for (auto& sl : slots)
        {
            switch (sl.state)
            {
                case Pending:
                    // Atmer/Geräusche aussortieren: echte Silbe = Energie unten > oben, ausreichend laut
                    // Klicks/Schmatzer aussortieren: die Silbe muss das ganze Prüffenster über tragen
                    if (sl.i < checkN && loE > hiE * 1.3 && lf > -45.0) ++sl.votes;
                    if (li > -42.0) ++sl.sustain;
                    if (sl.i < (int) sl.pend.size()) sl.pend[(size_t) sl.i] = (float) li;
                    if (++sl.i >= skipN)
                    {
                        if (sl.votes > checkN / 2 && sl.sustain > skipN * 85 / 100)
                        {
                            // Ausrichtung auf den eigentlichen Stimmeinsatz (Körper der Silbe), nicht auf das erste Geräusch
                            float mx = -120.0f; for (int k = 0; k < skipN; ++k) mx = std::max (mx, sl.pend[(size_t) k]);
                            int a = 0; while (a < skipN - 1 && sl.pend[(size_t) a] < mx - 9.0f) ++a;
                            sl.onset += a;
                            sl.state = Capturing; sl.i = 0;
                        }
                        else { sl.state = Idle; lastOnset = -1000000000LL; }
                    }
                    break;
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
                    const int playLen = sl.len - sl.first, overlap = (int) (0.065 * fs);
                    if (t >= sl.onset + sl.lookahead + overlap - playLen) { sl.state = Playing; sl.i = 0; }
                    break;
                }
                case Playing:
                {
                    const int playLen = sl.len - sl.first;
                    const int idx = sl.len - 1 - sl.i;
                    const double fin = std::min (1.0, sl.i / (0.15 * playLen));
                    const double xf = std::min (1.0, (playLen - sl.i) / (0.07 * fs));
                    const double fout = std::sin (xf * kPi * 0.5);          // weiche Überblendung unter das Wort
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
    enum State { Idle, Pending, Capturing, Rendering, Waiting, Playing };
    struct Slot { State state = Idle; long long onset = 0; int i = 0, len = 0, cap = 0, lookahead = 0, first = 0, votes = 0, sustain = 0; std::vector<float> pend; std::array<std::vector<float>, 2> render; std::vector<float> snip; FdnReverb rev; };
    double fs = 48000, ph = 0, fb = 0, envF = 0, envS = 0, fAtt = 0, fRel = 0, sRel = 0, loE = 0, hiE = 0, bandA = 0, bandR = 0, envI = 0, iAtt = 0, iRel = 0;
    long long lastOnset = 0;
    DelayLine line, dr; Biquad hp, lp, loDet, hiDet; FdnReverb ghost;
    std::array<Slot, kSlots> slots;
};

//==============================================================================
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
// PITCHDOWN: linearer Tonhöhen-Drift nach unten (An/Aus startet den Drift neu)
//   MAIN: die Hauptstimme selbst wird gepitcht · DUB: abwärts driftende Kopie mit Dub-Echo, Hauptstimme bleibt
class PitchDrift
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate; win = 0.05 * fs;
        for (auto& l : line) l.prepare ((int) (win * 2.5) + 16);
        echo.prepare ((int) (2.2 * fs)); echoLp.lowPass (fs, 2500); echoHp.highPass (fs, 200);
        fadeStep = 1.0 / (0.012 * fs);
        reset();
    }
    void reset() { for (auto& l : line) l.reset(); echo.reset(); echoLp.reset(); echoHp.reset(); ph = 0; on = false; mix = 0; elapsed = 0; fb = 0; running = false; finished = false; progress = 0; }

    static double timeQuarters (int i) { static const double q[6] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 }; return q[std::clamp (i, 0, 5)]; }

    // l/r in place (MAIN) bzw. Rückgabe des Dub-Layers (DUB)
    inline void process (double& l, double& r, int numCh, bool enabled, bool dub, int timeIdx, double depthSemis, double bpm, double level, double& dubL, double& dubR)
    {
        // GO: steigende Flanke startet den Drift; nach Ablauf der Zeit geht die Stimme von selbst zurück auf normal
        if (enabled && ! on) { on = true; running = true; elapsed = 0; ph = 0; for (auto& d : line) d.reset(); }
        if (! enabled) { on = false; running = false; }
        const double T = timeQuarters (timeIdx) * 60.0 / std::clamp (bpm, 30.0, 300.0) * fs;
        if (running && elapsed >= T) { running = false; finished = true; }
        mix = std::clamp (mix + (running ? fadeStep : -fadeStep), 0.0, 1.0);
        dubL = dubR = 0;
        line[0].push (l); line[1].push (r);
        if (mix <= 0.0 && std::abs (fb) < 1e-6) { fb = 0; progress = 0; return; }

        if (running) elapsed += 1.0;
        progress = running ? std::min (1.0, elapsed / std::max (1.0, T)) : 0.0;
        const double semis = -depthSemis * std::min (1.0, elapsed / std::max (1.0, T));
        const double ratio = std::pow (2.0, semis / 12.0);
        ph += (1.0 - ratio) / win; ph -= std::floor (ph);
        const double p2 = std::fmod (ph + 0.5, 1.0);
        const double wa = std::sin (kPi * ph), wb = std::sin (kPi * p2);
        auto shifted = [&] (DelayLine& d) { return d.read (1.0 + ph * win) * wa * wa + d.read (1.0 + p2 * win) * wb * wb; };
        const double sl = shifted (line[0]), sr = numCh > 1 ? shifted (line[1]) : sl;

        if (! dub) { l += mix * (sl - l); r += mix * (sr - r); fb = 0; return; }
        // DUB: driftende Kopie + dunkles Echo (1/4), das Echo klingt nach dem Ende natürlich aus
        const double m = 0.5 * (sl + sr) * mix;
        echo.push (echoHp.process (m, 0) + fb * 0.45);
        const double e = echoLp.process (echo.read (std::clamp (60.0 / std::clamp (bpm, 30.0, 300.0), 0.1, 2.0) * fs), 0);
        fb = e;
        dubL = (sl * mix + e * 0.7) * level; dubR = (sr * mix + e * 0.55) * level;
    }
    // vom Audio-Thread gesetzt, vom Prozessor abgeholt (GO-Button springt zurück)
    bool takeFinished() { const bool f = finished; finished = false; return f; }
    double progress = 0;
private:
    double fs = 48000, win = 2400, ph = 0, mix = 0, fadeStep = 0.001, elapsed = 0, fb = 0;
    bool on = false, running = false, finished = false;
    std::array<DelayLine, 2> line;
    DelayLine echo; Biquad echoLp, echoHp;
};

//==============================================================================
enum CreativeFx { cfOctave = 0, cfDouble, cfChoir, cfStadium, cfMonster, cfVinyl, cfGate, cfGlide, cfReverse, cfCount };

struct CreativeParams
{
    std::array<float, cfCount> level {};
    std::array<bool, cfCount> solo {};   // Solo: Originalstimme stumm, nur gesolote Effekte hörbar
    int reverseDiv = 1, gateDiv = 2;
    double glideLen = 4.0, glideDepth = 7.0, glideStart = 0.25, glideTempo = 0.6;   // Sekunden, Halbtöne, Anteile
    double glideLC = 180.0, glideHC = 12000.0, octLC = 50.0, octHC = 6000.0;        // Low/High Cut der Effekte
    double monsterL = 3.0, monsterR = 6.0;           // MONSTER GANG: Halbtöne tiefer, links / rechts
    bool octaveWide = true, enabled = true;
    double choirLimitHz = 440.0;                 // ab dieser Tonhöhe der Hauptstimme singt der Kinderchor eine Oktave tiefer
    bool pitchOn = false, pitchDub = false; int pitchTime = 2; double pitchDepth = 5.0, pitchLevel = 0.7;
    double bpm = 120, ppq = 0;       // ppq: Position am Blockanfang (Viertelnoten)
};

struct CreativeMeters { std::array<float, cfCount> level {}; float pitch = 0, pitchProgress = 0; bool voiced = false, choirLow = false, pitchFinished = false; };

#include "KMBurp.h"

class CreativeRack
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hist.prepare ((int) (6.0 * fs));
        tracker.prepare (fs);
        psolaBase = tracker.lookaheadSamples() + (int) (0.011 * fs);
        for (auto& l : look) l.prepare ((int) (5.0 * fs));
        gate.prepare (fs); glide.prepare (fs); reverse.prepare (fs); vinyl.prepare (fs); pitch.prepare (fs);
        octHP.highPass (fs, 50); octLP.lowPass (fs, 6000); octPk.peak (fs, 850, 1.0, 5.0); curOctLC = 50; curOctHC = 6000;
        Noise r (777u);

        // WARM OCTAVE: Klang des früheren Growl-Layers (dichter, leicht angerauter Unterton)
        auto octaveVoices = [] (bool wide)
        {
            PsolaVoice::Cfg a; a.ratio = 0.5; a.rho = 0.85; a.delayMs = 0; a.smoothMs = 20; a.driftCents = 10; a.seed = wide ? 71u : 61u; a.jitter = 0.012; a.ampVarDb = 2.0;
            PsolaVoice::Cfg b = a; b.seed = wide ? 72u : 62u; b.detuneCents = 15; b.delayMs = 2;
            a.pan = wide ? -1.0 : -0.3; b.pan = wide ? 1.0 : 0.3;
            if (wide) { a.detuneCents = -8; b.detuneCents = 10; b.delayMs = 9; }
            return std::vector<PsolaVoice::Cfg> { a, b };
        };
        { VoiceLayer::Setup s; s.hp = 30; s.lp = 16000; s.gain = 1.2; s.voices = octaveVoices (false); octMono.prepare (fs, s); }
        { VoiceLayer::Setup s; s.hp = 30; s.lp = 16000; s.gain = 1.2; s.voices = octaveVoices (true);  octWide.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 100; s.lp = 12000; s.gain = 1.0;
          const double dl[3] = { 12, 22, 30 }, pans[3] = { -0.85, 0.85, -0.25 }, rho[3] = { 0.98, 1.02, 1.0 }, lp[3] = { 9000, 7500, 0 };
          for (int i = 0; i < 3; ++i)
          { PsolaVoice::Cfg c; c.ratio = 1.0; c.rho = rho[i]; c.delayMs = dl[i]; c.smoothMs = 35; c.driftCents = 7; c.pan = pans[i]; c.voicedOnly = false;
            c.seed = (uint32_t) (31 + i); c.jitter = 0.003; c.ampVarDb = 1.5; c.lpHz = lp[i]; s.voices.push_back (c); }
          doubles.prepare (fs, s); }

        // KINDERCHOR: identische Besetzung zweimal – +12 und Unisono (unterhalb/oberhalb der Oktavgrenze)
        for (int layer = 0; layer < 2; ++layer)
        { VoiceLayer::Setup s; s.hp = 300; s.lp = 10000; s.gain = 1.35; s.useRoom = true; s.roomSize = 0.9; s.roomRt = 1.4; s.roomDamp = 6500; s.roomPre = 10; s.roomWet = 0.5;
          Noise cr (999u);
          for (int i = 0; i < 10; ++i)
          { PsolaVoice::Cfg c; c.ratio = layer == 0 ? 2.0 : 1.0; c.rho = 1.04 + 0.28 * cr.uni(); c.delayMs = 4.0 + 14.0 * cr.uni(); c.smoothMs = 70.0 + 40.0 * cr.uni();
            c.driftCents = 9; c.pan = -1.0 + 2.0 * i / 9.0; c.seed = (uint32_t) (21 + i);
            c.vibRate = 4.3 + 1.6 * cr.uni(); c.vibCents = 4.0 + 6.0 * cr.uni(); c.jitter = 0.005; c.ampVarDb = 3.5;
            c.lpHz = 5500.0 + 5000.0 * cr.uni(); c.detuneCents = (cr.uni() - 0.5) * 36.0;
            c.delayModMs = 10.0 + 12.0 * cr.uni(); c.delayModRate = 0.08 + 0.15 * cr.uni();
            s.voices.push_back (c); }
          (layer == 0 ? choirHi : choirLo).prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 160; s.lp = 8000; s.gain = 1.4; s.useRoom = true; s.roomSize = 1.7; s.roomRt = 3.4; s.roomDamp = 3800; s.roomPre = 45; s.roomWet = 0.85; s.dry = 0.6;
          for (int i = 0; i < 16; ++i)
          { const bool low = i % 4 == 2, high = (i == 5 || i == 10 || i == 15);
            PsolaVoice::Cfg c; c.ratio = high ? 2.0 : (low ? 0.5 : 1.0);
            c.rho = high ? 1.12 : (low ? 0.9 + 0.1 * r.uni() : 0.85 + 0.3 * r.uni());
            c.delayMs = 10.0 + 40.0 * r.uni(); c.smoothMs = 50.0 + 60.0 * r.uni(); c.driftCents = 16; c.pan = (i / 15.0) * 2.0 - 1.0; c.seed = (uint32_t) (101 + i);
            c.vibRate = 4.0 + 2.0 * r.uni(); c.vibCents = 6.0 + 12.0 * r.uni(); c.jitter = 0.006; c.ampVarDb = 3.0; c.lpHz = 4000.0 + 5000.0 * r.uni();
            c.gainDb = high ? -7.0 : 0.0;
            s.voices.push_back (c); }
          stadium.prepare (fs, s); }

        { VoiceLayer::Setup s; s.hp = 90; s.lp = 9000; s.gain = 1.2;
          PsolaVoice::Cfg a; a.ratio = std::pow (2.0, -3.0 / 12.0); a.rho = 0.96; a.delayMs = 0; a.smoothMs = 25; a.driftCents = 4; a.pan = -0.95; a.seed = 51; a.voicedOnly = false;
          PsolaVoice::Cfg b = a; b.ratio = std::pow (2.0, -6.0 / 12.0); b.rho = 0.92; b.delayMs = 2; b.pan = 0.95; b.seed = 52;
          s.voices = { a, b };
          monster.prepare (fs, s); }

        smC = timeCoef (25.0, fs);
        choirXC = timeCoef (60.0, fs); stadAvgC = timeCoef (6000.0, fs); stadTC = timeCoef (250.0, fs);
        modeXStep = 1.0 / (0.03 * fs);
        reset();
    }

    void reset()
    {
        hist.reset(); tracker.reset(); for (auto& l : look) l.reset();
        octMono.reset(); octWide.reset(); doubles.reset(); choirHi.reset(); choirLo.reset(); stadium.reset(); monster.reset();
        gate.reset(); glide.reset(); reverse.reset(); vinyl.reset(); pitch.reset();
        octHP.reset(); octLP.reset(); octPk.reset();
        lv.fill (0.0); L = 0; t = 0; ppq = 0; lastBlockPpq = -1; choirX = 0; choirLow = false; wideX = 1; enK = 1; stadAvg = 60.0; stadT = stadTgt = 0.5;
    }

    void setParams (const CreativeParams& p)
    {
        prm = p;
        if (p.ppq != lastBlockPpq) { ppq = p.ppq; lastBlockPpq = p.ppq; }
    }

    bool pitchLayersOn() const
    {
        if (! prm.enabled) return false;
        for (int i : { (int) cfOctave, (int) cfDouble, (int) cfChoir, (int) cfStadium, (int) cfMonster })
            if (prm.level[(size_t) i] > 0.005f) return true;
        return false;
    }
    int requiredLookahead() const
    {
        int need = pitchLayersOn() ? psolaBase : 0;
        if (prm.enabled && prm.level[cfReverse] > 0.005f) need = std::max (need, ReverseFx::preLookahead (fs, prm.reverseDiv, prm.bpm));
        return need;
    }
    int currentLookahead() const { return L; }

    inline void process (double& l, double& r, int numCh)
    {
        const int req = requiredLookahead();
        if (req != L && (req == 0 || L == 0 || std::abs (req - L) > (int) (0.01 * fs))) L = req;

        const double xMono = numCh > 1 ? 0.5 * (l + r) : l;
        look[0].push (l); look[1].push (r);
        double dl = L > 0 ? look[0].readInt (L) : l, dr = L > 0 ? look[1].readInt (L) : r;
        ppq += prm.bpm / 60.0 / fs;
        enK = std::clamp (enK + (prm.enabled ? 1.0 : -1.0) / (0.02 * fs), 0.0, 1.0);

        // PITCHDOWN (MAIN wirkt auf die Hauptstimme selbst)
        double pdL = 0, pdR = 0;
        pitch.process (dl, dr, numCh, prm.enabled && prm.pitchOn, prm.pitchDub, prm.pitchTime, prm.pitchDepth, prm.bpm, prm.pitchLevel, pdL, pdR);
        const double dMono = numCh > 1 ? 0.5 * (dl + dr) : dl;

        bool any = false;
        for (int i = 0; i < cfCount; ++i)
        {
            const float target = prm.enabled ? prm.level[(size_t) i] : 0.0f;
            lv[(size_t) i] += smC * (target - lv[(size_t) i]); if (lv[(size_t) i] > 1e-4) any = true;
        }

        hist.push (xMono);
        // Tonhöhe immer messen, solange CREATIVE an ist (für die Notenanzeige beim Kinderchor)
        if (prm.enabled) tracker.push (hist.at ((double) hist.now() - 1.0 - std::max (0.0, (double) (L - tracker.lookaheadSamples()))));
        ++t;

        bool anySolo = false;
        if (prm.enabled) for (bool sv : prm.solo) anySolo = anySolo || sv;
        if (! any) { l = anySolo ? 0.0 : dl + pdL; if (numCh > 1) r = anySolo ? 0.0 : dr + pdR; return; }

        auto gain = [] (double v) { return 2.0 * v * v; };
        double addL = pdL, addR = pdR, soloL = 0, soloR = 0, a, b;
        auto acc = [&] (int i, double x, double y) { addL += x; addR += y; if (prm.solo[(size_t) i]) { soloL += x; soloR += y; } };
        auto on = [this] (int i) { return lv[(size_t) i] > 1e-4; };
        const double base = (double) L;

        if (on (cfOctave))
        {
            if (std::abs (prm.octLC - curOctLC) > 0.5) { curOctLC = prm.octLC; octHP.highPass (fs, std::clamp (curOctLC, 20.0, 0.45 * fs)); }
            if (std::abs (prm.octHC - curOctHC) > 1.0) { curOctHC = prm.octHC; octLP.lowPass (fs, std::clamp (curOctHC, 60.0, 0.45 * fs)); }
            wideX = std::clamp (wideX + (prm.octaveWide ? modeXStep : -modeXStep), 0.0, 1.0);
            double ml = 0, mr = 0, wl = 0, wr = 0;
            if (wideX < 1.0) octMono.process (hist, tracker, base, ml, mr);
            if (wideX > 0.0)
            {
                octWide.process (hist, tracker, base, wl, wr);
                const double mid = 0.5 * (wl + wr), side = 0.5 * (wl - wr) * 2.2;
                wl = mid * 0.8 + side; wr = mid * 0.8 - side;
            }
            a = ml + wideX * (wl - ml); b = mr + wideX * (wr - mr);
            a = octPk.process (octLP.process (octHP.process (std::tanh (a * 6.0) * 0.35, 0), 0), 0);
            b = octPk.process (octLP.process (octHP.process (std::tanh (b * 6.0) * 0.35, 1), 1), 1);
            acc (cfOctave, a * gain (lv[cfOctave]), b * gain (lv[cfOctave]));
        }
        if (on (cfDouble))  { doubles.process (hist, tracker, base, a, b); acc (cfDouble, a * gain (lv[cfDouble]), b * gain (lv[cfDouble])); }
        if (on (cfChoir))
        {
            // Oktavgrenze mit 1 Halbton Hysterese und weicher Überblendung (60 ms) – keine Sprünge
            if (tracker.voiced)
            {
                // Grenzton selbst singt schon unisono, der Halbton darunter noch +12 (Hysterese dazwischen)
                const double up = prm.choirLimitHz * std::pow (2.0, -0.3 / 12.0), dn = prm.choirLimitHz * std::pow (2.0, -0.7 / 12.0);
                if (! choirLow && tracker.f0 > up) choirLow = true;
                else if (choirLow && tracker.f0 < dn) choirLow = false;
            }
            choirX += choirXC * ((choirLow ? 1.0 : 0.0) - choirX);
            double hl = 0, hr = 0, ll = 0, lr = 0;
            choirHi.process (hist, tracker, base, hl, hr);
            choirLo.process (hist, tracker, base, ll, lr);
            const double gh = std::cos (choirX * kPi * 0.5), gl = std::sin (choirX * kPi * 0.5);
            a = hl * gh + ll * gl; b = hr * gh + lr * gl;
            acc (cfChoir, a * gain (lv[cfChoir]), b * gain (lv[cfChoir]));
        }
        if (on (cfStadium))
        {
            // Oktav-Ausgleich: singt die Stimme hoch, rücken die tiefen Chorstimmen nach vorn, singt sie tief, die hohen –
            // es bekommt immer das mehr Gewicht, was gerade fehlt. Gleitet mit (250 ms), auch innerhalb einer Linie.
            if (tracker.voiced && tracker.f0 > 50.0)
            {
                const double m = 69.0 + 12.0 * std::log2 (tracker.f0 / 440.0);
                stadAvg += stadAvgC * (m - stadAvg);                              // eigene Lage des Sängers (einige Sekunden)
                const double tAbs = std::clamp ((m - 50.0) / 24.0, 0.0, 1.0);     // D3 .. D5
                const double tRel = std::clamp (0.5 + (m - stadAvg) / 14.0, 0.0, 1.0);
                stadTgt = 0.5 * tAbs + 0.5 * tRel;
            }
            stadT += stadTC * (stadTgt - stadT);
            stadium.setGroupGains (1.0, std::exp (0.115129 * (-5.0 + 11.0 * stadT)), std::exp (0.115129 * (6.0 - 11.0 * stadT)));
            stadium.process (hist, tracker, base, a, b); acc (cfStadium, a * gain (lv[cfStadium]), b * gain (lv[cfStadium]));
        }
        if (on (cfMonster))
        {
            if (prm.monsterL != curMonL || prm.monsterR != curMonR)
            {   // tiefer = auch etwas dunklere Klangfarbe (Formant), damit es natürlich bleibt
                curMonL = prm.monsterL; curMonR = prm.monsterR;
                monster.setVoicePitch (0, std::pow (2.0, -curMonL / 12.0), 1.0 - 0.0133 * curMonL);
                monster.setVoicePitch (1, std::pow (2.0, -curMonR / 12.0), 1.0 - 0.0133 * curMonR);
            }
        }
        if (on (cfMonster)) { monster.process (hist, tracker, base, a, b); acc (cfMonster, a * gain (lv[cfMonster]), b * gain (lv[cfMonster])); }
        if (on (cfVinyl))   { vinyl.process (dMono, a, b);                 acc (cfVinyl, a * gain (lv[cfVinyl]), b * gain (lv[cfVinyl])); }
        if (on (cfGlide))   { glide.setCuts (prm.glideLC, prm.glideHC); glide.process (dMono, GlideVerb::shapeFrom (prm.glideLen, prm.glideDepth, prm.glideStart, prm.glideTempo), a, b); acc (cfGlide, a * gain (lv[cfGlide]), b * gain (lv[cfGlide])); }
        if (on (cfReverse)) { reverse.processPre (t, xMono, L, prm.reverseDiv, prm.bpm, a, b); acc (cfReverse, a * gain (lv[cfReverse]), b * gain (lv[cfReverse])); }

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

    bool takePitchFinished() { return pitch.takeFinished(); }
    CreativeMeters meters() const
    {
        CreativeMeters c;
        c.level = { (float) std::max (octMono.level, octWide.level), (float) doubles.level, (float) std::max (choirHi.level, choirLo.level),
                    (float) stadium.level, (float) monster.level, (float) vinyl.level, (float) gate.level, (float) glide.level, (float) reverse.level };
        c.pitch = (float) (tracker.voiced ? tracker.f0 : 0.0); c.voiced = tracker.voiced; c.choirLow = choirLow;
        c.pitchProgress = (float) pitch.progress;
        return c;
    }

private:
    double fs = 48000, smC = 0.001, ppq = 0, lastBlockPpq = -1, choirX = 0, choirXC = 0.001, wideX = 1, modeXStep = 0.001, enK = 1;
    bool choirLow = false;
    double stadAvg = 60.0, stadAvgC = 0.0, stadT = 0.5, stadTgt = 0.5, stadTC = 0.0;     // STADIUM CHANT: Oktav-Ausgleich
    int psolaBase = 2500, L = 0;
    long long t = 0;
    CreativeParams prm;
    History hist;
    PitchTracker tracker;
    std::array<DelayLine, 2> look;
    VoiceLayer octMono, octWide, doubles, choirHi, choirLo, stadium, monster;
    double curMonL = 3.0, curMonR = 6.0;
    RhythmicGate gate; GlideVerb glide; ReverseFx reverse; VinylGhost vinyl; PitchDrift pitch;
    Biquad octHP, octLP, octPk;
    double curOctLC = 50, curOctHC = 6000;
    std::array<double, cfCount> lv {};
};

} // namespace km
