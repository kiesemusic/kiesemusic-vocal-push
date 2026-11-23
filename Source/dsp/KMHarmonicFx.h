// KieseMusic Vocal Push – HARMONIC FX
//   HARMONIC DELAY: Wiederholungen singen Harmonien zum gerade laufenden Akkord (fest oder zufällig, L/R eigene Notenwerte),
//                   optional ORBIT (Stimmen kreisen hörbar um den Kopf).
//   CHORD REVERB:   der Hall singt Akkordtöne; nach der Zeile folgt der Ausklang den neuen Akkorden (Stimmführung, Glide,
//                   der rechtzeitig beim neuen Akkord ankommt; FUTURE greift zusätzlich vor). Klangfarbe bleibt erhalten.
// Akkorde: über ARA vom Chord Detector (ganzer Song im Voraus), sonst live aus dem Sidechain, sonst aus der Tonart.
#pragma once
#include "KMDsp.h"
#include "KMSpace.h"
#include "KMCreative.h"
#include "KMChords.h"
#include <array>
#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

namespace km::hfx
{
constexpr int kMaxRepeats = 6;
constexpr int kMaxRevVoices = 3;

struct Seg { double s = 0, e = 0; int chord = -1; };
struct Context
{
    bool playing = false; double t0 = 0;              // Projektzeit am Blockanfang (s)
    int nseg = 0; std::array<Seg, 32> segs {};        // Akkorde rund um die Abspielposition (ARA)
    int keyTonic = 4; bool keyMinor = true;           // Rückfall: Tonart
    double bpm = 120;
};
enum Role { rThirdUp = 0, rThirdDown, rFifthUp, rFifthDown, rOctUp, rOctDown, rRoot, rCount };
struct DelayParams { bool on = false; float mix = 0.35f, fb = 0.5f, duck = 0.4f, orbitRate = 0.2f; int divL = 2, divR = 1, mode = 0, roleL = rThirdUp, roleR = rFifthDown, octaves = 1; bool orbit = false; };
struct ReverbParams { bool on = false; float mix = 0.4f, size = 0.6f, glide = 0.35f, duck = 0.3f, orbitRate = 0.12f; int voicing = 0, character = 0; bool future = false, orbit = false; };
struct Meters
{
    int chord = -1, nextChord = -1; double nextChange = -1, songTime = 0; bool fromAra = false, live = false;
    std::array<int, 2 * kMaxRepeats> dNote {}; std::array<float, 2 * kMaxRepeats> dLevel {}, dAngle {};
    std::array<float, kMaxRevVoices> rNote {}; std::array<float, kMaxRevVoices> rLevel {}; float rAngle = 0;
    int revVoices = 0; float leadNote = -1;
};

// Notenwerte: 1/2, 1/4., 1/4, 1/4T, 1/8., 1/8, 1/8T, 1/16
inline double divBeats (int d) { static const double b[8] = { 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25 }; return b[std::clamp (d, 0, 7)]; }

//------------------------------------------------------------------------------
inline std::array<int, 3> chordPcs (int c) { const int r = c / 2; return { r % 12, (r + ((c & 1) ? 3 : 4)) % 12, (r + 7) % 12 }; }
inline bool inChord (int n, int c) { const int pc = ((n % 12) + 12) % 12; for (int p : chordPcs (c)) if (p == pc) return true; return false; }
inline bool inKey (int n, int tonic, bool minor)
{
    static const int maj[7] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[7] = { 0, 2, 3, 5, 7, 8, 10 };
    const int pc = (((n - tonic) % 12) + 12) % 12; for (int i = 0; i < 7; ++i) if ((minor ? mnr : maj)[i] == pc) return true; return false;
}
// Harmonie-Ton einer Rolle zum Lead-Ton (passend zum Akkord, sonst zur Tonart)
inline int roleNote (int lead, int role, int chord, int tonic, bool minor)
{
    if (role == rOctUp) return lead + 12;
    if (role == rOctDown) return lead - 12;
    auto ok = [&] (int n) { return chord >= 0 ? inChord (n, chord) : inKey (n, tonic, minor); };
    if (role == rRoot)
    {
        const int r = chord >= 0 ? chord / 2 : tonic;
        int n = lead - ((((lead - r) % 12) + 12) % 12); if (n == lead) n -= 12; return n;
    }
    const bool up = role == rThirdUp || role == rFifthUp;
    const bool third = role == rThirdUp || role == rThirdDown;
    const int lo = third ? 3 : 6, hi = third ? 5 : 8;
    for (int d = lo; d <= hi; ++d) { const int n = up ? lead + d : lead - d; if (ok (n)) return n; }
    for (int d = 2; d <= 9; ++d) { const int n = up ? lead + d : lead - d; if (ok (n)) return n; }
    return up ? lead + (third ? 4 : 7) : lead - (third ? 3 : 5);
}

//------------------------------------------------------------------------------
// kleiner FFT (radix 2) für den formant-erhaltenden Tonhöhen-Shifter
class FFT
{
public:
    void prepare (int n) { N = n; tw.resize ((size_t) n / 2); for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.0, -2.0 * kPi * i / n); }
    void run (std::vector<std::complex<double>>& a, bool inv) const
    {
        const int n = N;
        for (int i = 1, j = 0; i < n; ++i) { int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < len / 2; ++k)
                {
                    auto w = tw[(size_t) (k * step)]; if (inv) w = std::conj (w);
                    const auto u = a[(size_t) (i + k)], v = a[(size_t) (i + k + len / 2)] * w;
                    a[(size_t) (i + k)] = u + v; a[(size_t) (i + k + len / 2)] = u - v;
                }
        }
        if (inv) for (auto& x : a) x /= (double) n;
    }
    int N = 0;
private:
    std::vector<std::complex<double>> tw;
};

// Phase-Vocoder-Shifter mit Formant-Hüllkurve (für Hall-Fahnen); feste Latenz = F
class PvShifter
{
public:
    static constexpr int F = 2048, H = 512;
    void prepare (const FFT* f) { fft = f; in.assign (F, 0.0); outAcc.assign (F + H, 0.0); outBuf.assign (H, 0.0); win.resize (F);
                                  for (int i = 0; i < F; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos (2 * kPi * i / F);
                                  buf.resize (F); prevPh.assign (F / 2 + 1, 0.0); acc.assign (F / 2 + 1, 0.0); mag.resize (F / 2 + 1); fine.resize (F / 2 + 1);
                                  inst.resize (F / 2 + 1); env.resize (F / 2 + 1); reset(); }
    void reset() { std::fill (in.begin(), in.end(), 0.0); std::fill (outAcc.begin(), outAcc.end(), 0.0); std::fill (outBuf.begin(), outBuf.end(), 0.0);
                   std::fill (prevPh.begin(), prevPh.end(), 0.0); std::fill (acc.begin(), acc.end(), 0.0); pos = 0; eIn = eOut = 1e-9; }
    // nur mitschreiben (keine Berechnung) – hält den Puffer aktuell, solange nicht verschoben wird
    inline void pushOnly (double x)
    {
        in[(size_t) ((wp + pos) % F)] = x; outBuf[(size_t) pos] = 0.0;
        if (++pos >= H) { pos = 0; wp = (wp + H) % F; std::fill (outAcc.begin(), outAcc.end(), 0.0); }
    }
    inline double process (double x, double semis)
    {
        in[(size_t) ((wp + pos) % F)] = x;   // Ringpuffer
        const double y = outBuf[(size_t) pos];
        if (++pos >= H) { pos = 0; wp = (wp + H) % F; frame (semis); }
        return y;
    }
private:
    void frame (double semis)
    {
        const int K = F / 2 + 1;
        double ei = 0;
        for (int i = 0; i < F; ++i) { const double v = in[(size_t) ((wp + i) % F)]; ei += v * v; buf[(size_t) i] = v * win[(size_t) i]; }
        fft->run (buf, false);
        const double r = std::pow (2.0, semis / 12.0);
        for (int k = 0; k < K; ++k)
        {
            mag[(size_t) k] = std::abs (buf[(size_t) k]) + 1e-12;
            const double ph = std::arg (buf[(size_t) k]);
            const double om = 2 * kPi * k * H / F;
            double d = ph - prevPh[(size_t) k] - om; prevPh[(size_t) k] = ph;
            d -= 2 * kPi * std::floor ((d + kPi) / (2 * kPi));
            inst[(size_t) k] = om + d;
        }
        // Formant-Hüllkurve: geglättetes Log-Spektrum (gleitender Mittelwert über ~ 300 Hz)
        const int sw = 6;
        double run = 0; int cnt = 0;
        for (int k = 0; k < K; ++k) mag[(size_t) k] = std::log (mag[(size_t) k]);
        for (int k = 0; k < K; ++k)
        {
            run = 0; cnt = 0;
            for (int j = std::max (0, k - sw); j <= std::min (K - 1, k + sw); ++j) { run += mag[(size_t) j]; ++cnt; }
            env[(size_t) k] = run / cnt;
        }
        for (int k = 0; k < K; ++k) fine[(size_t) k] = std::exp (mag[(size_t) k] - env[(size_t) k]);
        for (int k = 0; k < K; ++k)
        {
            const double src = k / r; const int i0 = (int) src; const double fr = src - i0;
            double fn = 0, in2 = 0;
            if (i0 + 1 < K) { fn = fine[(size_t) i0] * (1 - fr) + fine[(size_t) i0 + 1] * fr; in2 = (inst[(size_t) i0] * (1 - fr) + inst[(size_t) i0 + 1] * fr) * r; }
            acc[(size_t) k] += in2;
            buf[(size_t) k] = std::polar (fn * std::exp (env[(size_t) k]), acc[(size_t) k]);
        }
        for (int k = 1; k < F / 2; ++k) buf[(size_t) (F - k)] = std::conj (buf[(size_t) k]);
        fft->run (buf, true);
        double eo = 0;
        for (int i = 0; i < F; ++i) { const double v = buf[(size_t) i].real() * win[(size_t) i]; outAcc[(size_t) i] += v; }
        for (int i = 0; i < H; ++i) eo += outAcc[(size_t) i] * outAcc[(size_t) i];
        // Energie erhalten (sonst wird es beim Gleiten leiser)
        eIn += 0.3 * (ei / F * H - eIn); eOut += 0.3 * (eo / (1.5 * 1.5) - eOut);
        const double g = std::clamp (std::sqrt (std::max (eIn, 1e-14) / std::max (eOut, 1e-14)), 0.3, 3.0);
        gS += 0.4 * (g - gS);
        const double norm = 1.0 / 1.5;   // Summe der quadrierten Hann-Fenster bei 4-facher Überlappung
        for (int i = 0; i < H; ++i) outBuf[(size_t) i] = outAcc[(size_t) i] * norm * gS;
        std::move (outAcc.begin() + H, outAcc.end(), outAcc.begin());
        std::fill (outAcc.end() - H, outAcc.end(), 0.0);
    }
    const FFT* fft = nullptr;
    std::vector<double> in, outAcc, outBuf, win, prevPh, acc, mag, fine, inst, env;
    std::vector<std::complex<double>> buf;
    int pos = 0, wp = 0; double eIn = 1e-9, eOut = 1e-9, gS = 1.0;
};

//------------------------------------------------------------------------------
// ORBIT: Platzierung im Kreis (Laufzeit + Kopfschatten zwischen den Ohren, hinten dunkler/leiser)
class OrbitPlacer
{
public:
    void prepare (double f) { fs = f; for (auto& d : dl) d.prepare (64); lpC = 1.0 - std::exp (-2 * kPi * 1800.0 / fs); bC = 1.0 - std::exp (-2 * kPi * 2500.0 / fs); }
    void reset() { for (auto& d : dl) d.reset(); for (auto& z : lz) z = 0; for (auto& z : bz) z = 0; }
    inline void process (double x, double angle, double& outL, double& outR)
    {
        const double s = std::sin (angle), c = std::cos (angle);
        const double itd = 0.00065 * fs;
        dl[0].push (x); dl[1].push (x);
        double L = dl[0].read (2.0 + std::max (0.0, s) * itd), R = dl[1].read (2.0 + std::max (0.0, -s) * itd);
        lz[0] += lpC * (L - lz[0]); lz[1] += lpC * (R - lz[1]);
        const double shL = std::max (0.0, s), shR = std::max (0.0, -s);
        L = L * (1 - 0.7 * shL) + lz[0] * 0.7 * shL; R = R * (1 - 0.7 * shR) + lz[1] * 0.7 * shR;
        const double back = std::max (0.0, -c);
        bz[0] += bC * (L - bz[0]); bz[1] += bC * (R - bz[1]);
        L = L * (1 - 0.6 * back) + bz[0] * 0.6 * back; R = R * (1 - 0.6 * back) + bz[1] * 0.6 * back;
        const double g = 1.0 - 0.35 * back;
        outL += L * g * std::sqrt (0.5 * (1 - 0.85 * s)) * 1.4;
        outR += R * g * std::sqrt (0.5 * (1 + 0.85 * s)) * 1.4;
    }
private:
    double fs = 48000, lpC = 0.2, bC = 0.3; std::array<DelayLine, 2> dl; double lz[2] {}, bz[2] {};
};

//------------------------------------------------------------------------------
// PSOLA-Leser: liest die Hauptstimme an beliebiger Stelle der Vergangenheit und singt sie um "semis" verschoben
// (Perioden bleiben gleich lang = Klangfarbe bleibt)
class PsolaReader
{
public:
    void reset() { for (auto& g : gr) g.on = false; next = -1; haveLast = false; shiftSm = 0; }
    template <class PitchAt>
    inline double process (const History& h, long long t, double readCenter, PitchAt&& midiAt, double semis, bool glideShift = true)
    {
        if (glideShift) shiftSm += 0.004 * (semis - shiftSm); else shiftSm = semis;
        if (next < 0) next = (double) t;
        if ((double) t >= next)
        {
            const double m = midiAt (readCenter);
            const bool v = m > 0;
            const double Pin = v ? std::clamp (fsN / (440.0 * std::pow (2.0, (m - 69.0) / 12.0)), fsN / 1100.0, fsN / 60.0) : 0.006 * fsN;
            const double Pout = v ? Pin / std::pow (2.0, shiftSm / 12.0) : Pin;
            double rp = readCenter;
            if (v && haveLast && std::abs (rp - lastRead) < 6.0 * Pin) rp = lastRead + std::round ((rp - lastRead) / Pin) * Pin;
            lastRead = rp; haveLast = v;
            Grain* s = &gr[0]; for (auto& g : gr) if (! g.on) { s = &g; break; }
            s->on = true; s->start = (double) t; s->center = rp; s->len = 2.0 * Pin; s->gain = std::clamp (2.0 * Pout / s->len, 0.3, 1.6);
            next += Pout; if (next < (double) t) next = (double) t + Pout;
        }
        double y = 0;
        for (auto& g : gr)
        {
            if (! g.on) continue;
            const double k = (double) t - g.start;
            if (k >= g.len) { g.on = false; continue; }
            y += (0.5 - 0.5 * std::cos (2.0 * kPi * k / g.len)) * g.gain * h.at (g.center + (k - 0.5 * g.len));
        }
        return y;
    }
    double fsN = 48000;
private:
    struct Grain { bool on = false; double start = 0, len = 0, center = 0, gain = 0; };
    std::array<Grain, 8> gr;
    double next = -1, lastRead = 0, shiftSm = 0; bool haveLast = false;
};

//==============================================================================
class HarmonicFx
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hist.prepare ((int) (9.0 * fs));
        tracker.prepare (fs); trackL = tracker.lookaheadSamples();
        pStep = 64; pitchN = (int) (9.0 * fs / pStep) + 4; pitch.assign ((size_t) pitchN, 0.0f);
        for (auto& v : dv) { v.rd.fsN = fs; v.orbit.prepare (fs); }
        for (int s = 0; s < 2; ++s) { dHp[s].highPass (fs, 220.0); dLp[s].lowPass (fs, 7000.0); }
        fft.prepare (PvShifter::F);
        for (auto& rv : rvoice)
        {
            rv.rd.fsN = fs; rv.orbit.prepare (fs);
            for (auto& in : rv.inst) { in.verb.prepare (fs); for (auto& p : in.pv) p.prepare (&fft); in.bypass[0].prepare (PvShifter::F + 8); in.bypass[1].prepare (PvShifter::F + 8); }
        }
        rHp.highPass (fs, 250.0); rLp.lowPass (fs, 9000.0);
        scRing.assign ((size_t) (0.6 * fs), 0.0f);
        duckA = timeCoef (8.0, fs); duckR = timeCoef (250.0, fs);
        reset();
    }
    void reset()
    {
        hist.reset(); tracker.reset(); std::fill (pitch.begin(), pitch.end(), 0.0f);
        for (auto& v : dv) { v.rd.reset(); v.orbit.reset(); }
        for (auto& rv : rvoice) { rv.rd.reset(); rv.orbit.reset(); for (auto& in : rv.inst) { in.verb.reset(); for (auto& p : in.pv) p.reset(); in.bypass[0].reset(); in.bypass[1].reset(); in.mix = 0; } }
        liveDec.reset(); liveChord = -1; scPos = 0; scCnt = 0; env = 0; voicing.fill (-1); haveVoicing = false; curInst = 0; leadAvg = 62; lastLead = -1;
        clock = 0;
    }
    int latencySamples() const { return 0; }   // Effekte (Delay/Hall) brauchen keine Ausrichtung

    void setBlock (const Context& c, const DelayParams& d, const ReverbParams& r) { ctx = c; dp = d; rp = r; blockStart = hist.now(); }
    const Meters& meters() const { return met; }

    // lead: trockene Hauptstimme (mono), sc: Sidechain (mono, 0 wenn keiner); Ausgabe wird zu outL/outR addiert
    inline void process (double lead, double sc, double& outL, double& outR)
    {
        const long long t = hist.now();
        hist.push (lead);
        tracker.push (lead);
        {   // Tonhöhe der Hauptstimme merken (zeitrichtig: Tracker hängt um trackL hinterher)
            const long long tp = t - trackL;
            if (tp >= 0 && tp % pStep == 0)
                pitch[(size_t) ((tp / pStep) % pitchN)] = tracker.voiced ? (float) (69.0 + 12.0 * std::log2 (tracker.f0 / 440.0)) : 0.0f;
        }
        // Live-Akkorde aus dem Sidechain (wenn ARA keine liefert)
        scRing[(size_t) scPos] = (float) sc; scPos = (scPos + 1) % (int) scRing.size();
        if (++scCnt >= (int) (0.1 * fs)) { scCnt = 0; liveStep(); }
        const double tsec = songTime (t);
        // Ducking (nach der Hauptstimme)
        const double a = std::abs (lead); env += (a > env ? duckA : duckR) * (a - env);
        const double duckLevel = std::min (1.0, env / 0.12);

        double wl = 0, wr = 0;
        if (dp.on || dActive > 0) processDelay (t, tsec, wl, wr);
        double rl = 0, rr = 0;
        if (rp.on || rActive > 0) processReverb (t, tsec, rl, rr);
        dActive = dp.on ? (int) (2 * fs) : std::max (0, dActive - 1);
        rActive = rp.on ? (int) (6 * fs) : std::max (0, rActive - 1);
        dFade += ((dp.on ? 1.0 : 0.0) - dFade) * 0.0008; rFade += ((rp.on ? 1.0 : 0.0) - rFade) * 0.0008;
        const double gd = dp.mix * dFade * (1.0 - dp.duck * 0.85 * duckLevel);
        const double gr = rp.mix * rFade * (1.0 - rp.duck * 0.85 * duckLevel);
        outL += wl * gd + rl * gr; outR += wr * gd + rr * gr;
        if ((t & 1023) == 0) updateMeters (t, tsec);
    }

private:
    //------------------------------------------------------------------ Zeit & Akkorde
    double songTime (long long t) const { return ctx.playing ? ctx.t0 + (double) (t - blockStart) / fs : (double) t / fs; }
    int chordAt (double ts) const
    {
        for (int i = 0; i < ctx.nseg; ++i) if (ts >= ctx.segs[(size_t) i].s && ts < ctx.segs[(size_t) i].e) return ctx.segs[(size_t) i].chord;
        if (ctx.nseg > 0 && ctx.playing) return -1;
        return liveChord;
    }
    // nächster Akkordwechsel nach ts (ARA): Zeit und Akkord
    bool nextChange (double ts, double& tc, int& nc) const
    {
        const int cur = chordAt (ts);
        double best = 1e9; int bc = -1;
        for (int i = 0; i < ctx.nseg; ++i)
        {
            const auto& sg = ctx.segs[(size_t) i];
            if (sg.s > ts && sg.s < best && sg.chord != cur) { best = sg.s; bc = sg.chord; }
        }
        if (bc < 0 && best > 1e8) return false;
        tc = best; nc = bc; return true;
    }
    void liveStep()
    {
        const long long n = (long long) scRing.size(); const int start = scPos;
        auto get = [&] (long long k) -> double { return scRing[(size_t) ((start + (k % n) + n) % n)]; };
        const auto d = chords::analyzeWindow (get, n - (long long) (0.25 * fs), n, fs);
        if (! d.valid) { if (++liveQuiet > 30) liveChord = -1; return; }
        liveQuiet = 0;
        liveDec.step (d, 0, 0, [this] (long long, int c) { liveChord = c; });
    }
    float midiAt (double pos) const
    {
        const long long i = (long long) std::floor (pos / pStep);
        if (i < 0 || pos > (double) (hist.now() - trackL)) return 0.0f;
        return pitch[(size_t) (i % pitchN)];
    }

    //------------------------------------------------------------------ HARMONIC DELAY
    struct DVoice { PsolaReader rd; OrbitPlacer orbit; int role = 0; bool wasVoiced = false; Noise rnd { 1 }; int note = -1; float lvl = 0; float angle = 0; };
    void processDelay (long long t, double tsec, double& wl, double& wr)
    {
        const double beat = 60.0 / std::max (40.0, ctx.bpm);
        const int reps = std::clamp ((int) std::ceil (std::log (0.04) / std::log (std::max (0.05, (double) dp.fb))), 1, kMaxRepeats);
        static const int rnd1[5] = { rThirdUp, rFifthUp, rThirdDown, rFifthDown, rRoot }, rnd2[7] = { rThirdUp, rFifthUp, rThirdDown, rFifthDown, rRoot, rOctUp, rOctDown };
        double side[2][2] = { { 0, 0 }, { 0, 0 } };
        for (int s = 0; s < 2; ++s)
        {
            const double T = divBeats (s == 0 ? dp.divL : dp.divR) * beat * fs;
            for (int k = 0; k < kMaxRepeats; ++k)
            {
                auto& v = dv[(size_t) (s * kMaxRepeats + k)];
                if (k >= reps) { v.lvl = 0; continue; }
                const double D = (k + 1) * T;
                const double rc = (double) t - D;
                if (rc < 8) continue;
                const float m = midiAt (rc);
                const bool voiced = m > 0;
                if (voiced && ! v.wasVoiced)        // neuer Ton/Phrase an dieser Wiederholung: Rolle (RANDOM) neu würfeln
                    v.role = dp.mode == 1 ? (dp.octaves >= 2 ? rnd2[(int) ((v.rnd.next() * 0.5 + 0.5) * 6.999)] : rnd1[(int) ((v.rnd.next() * 0.5 + 0.5) * 4.999)])
                                          : (s == 0 ? dp.roleL : dp.roleR);
                if (dp.mode == 0) v.role = s == 0 ? dp.roleL : dp.roleR;
                v.wasVoiced = voiced;
                double semis = 0;
                if (voiced)
                {
                    const int ln = (int) std::lround (m);
                    const int h = roleNote (ln, v.role, chordAt (tsec), ctx.keyTonic, ctx.keyMinor);   // Akkord JETZT (beim Erklingen)
                    semis = h - ln; v.note = h;
                }
                else v.note = -1;
                const double g = std::pow ((double) dp.fb, k) * 0.9;
                const double y = v.rd.process (hist, t, rc, [this] (double p) { return (double) midiAt (p); }, semis) * g;
                v.lvl = (float) (0.999 * v.lvl + 0.001 * std::abs (y));
                if (dp.orbit)
                {
                    const double ang = 2 * kPi * dp.orbitRate * tsec + (s == 0 ? 0.0 : kPi) + k * 0.7;
                    v.angle = (float) ang;
                    v.orbit.process (y, ang, side[s][0], side[s][1]);
                }
                else
                {
                    v.angle = (float) (s == 0 ? -1.2 : 1.2);
                    const double pan = s == 0 ? -0.85 : 0.85, ang = (pan * 0.5 + 0.5) * kPi * 0.5;
                    side[s][0] += y * std::cos (ang) * 1.3; side[s][1] += y * std::sin (ang) * 1.3;
                }
            }
        }
        for (int s = 0; s < 2; ++s)
        {
            wl += dLp[0].process (dHp[0].process (side[s][0], s), s);
            wr += dLp[1].process (dHp[1].process (side[s][1], s), s);
        }
    }

    //------------------------------------------------------------------ CHORD REVERB
    struct RInst { FdnReverb verb; std::array<PvShifter, 2> pv; std::array<DelayLine, 2> bypass; std::array<int, kMaxRevVoices> own {}; double mix = 0; bool feeding = false; double shiftMix = 0; };
    struct RVoice { PsolaReader rd; OrbitPlacer orbit; std::array<RInst, 2> inst; };

    // Stimmführung: neue Lage aus der alten (kleinste Gesamtbewegung, vollständiger Dreiklang)
    std::array<int, kMaxRevVoices> lead3 (int chord, const std::array<int, kMaxRevVoices>& prev, bool havePrev, int center) const
    {
        const auto pcs = chordPcs (chord);
        std::array<int, kMaxRevVoices> out {};
        if (rp.character == 1)
        {   // EPIC: weite Lage – Grundton tief, Quinte, Terz eine Oktave höher
            const int base = center - 12 - ((((center - 12 - pcs[0]) % 12) + 12) % 12);
            out = { base, base + 7, base + 12 + (((pcs[1] - pcs[0]) % 12) + 12) % 12 }; return out;
        }
        auto nearest = [&] (int pc, int ref) { int best = ref, bd = 99; for (int m = ref - 7; m <= ref + 7; ++m) if (((m % 12) + 12) % 12 == pc && std::abs (m - ref) < bd) { bd = std::abs (m - ref); best = m; } return best; };
        if (! havePrev) { for (int j = 0; j < 3; ++j) out[(size_t) j] = nearest (pcs[(size_t) j], center + (j - 1) * 4); std::sort (out.begin(), out.end()); return out; }
        static const int perms[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
        int bc = 1 << 30;
        for (auto& pm : perms)
        {
            std::array<int, 3> o {}; int cost = 0;
            for (int j = 0; j < 3; ++j) { o[(size_t) j] = nearest (pcs[(size_t) pm[j]], prev[(size_t) j]); cost += std::abs (o[(size_t) j] - prev[(size_t) j]); }
            if (cost < bc) { bc = cost; out = { o[0], o[1], o[2] }; }
        }
        return out;
    }
    int revVoiceCount() const { return rp.voicing == 0 ? 3 : 1; }
    // Ziel-Noten zur Zeit ts (mit Glide, der beim neuen Akkord ankommt)
    void revTargets (double ts, std::array<double, kMaxRevVoices>& tgt, std::array<int, kMaxRevVoices>& step)
    {
        int cur = chordAt (ts);
        if (cur < 0) cur = ctx.keyTonic * 2 + (ctx.keyMinor ? 1 : 0);      // ohne Akkord-Info: Grundakkord der Tonart
        if (cur != voicingChord)
        {
            const auto nv = cur >= 0 ? lead3 (cur, voicing, haveVoicing, (int) std::lround (leadAvg)) : voicing;
            if (cur >= 0) { voicing = nv; haveVoicing = true; } voicingChord = cur;
        }
        for (int j = 0; j < 3; ++j) { tgt[(size_t) j] = voicing[(size_t) j]; step[(size_t) j] = voicing[(size_t) j]; }
        double tc; int nc;
        const double glide = std::max (0.05, (double) rp.glide) * (rp.character == 2 ? 2.5 : 1.0);
        if (haveVoicing && nextChange (ts, tc, nc) && nc >= 0)
        {
            const double start = tc - glide - (rp.future ? 0.5 * 60.0 / std::max (40.0, ctx.bpm) : 0.0);
            if (ts >= start)
            {
                if (nextChord != nc || std::abs (nextAt - tc) > 1e-3) { nextVoicing = lead3 (nc, voicing, true, (int) std::lround (leadAvg)); nextChord = nc; nextAt = tc; }
                const double a = std::clamp ((ts - start) / std::max (1e-3, tc - start), 0.0, 1.0), g = 0.5 - 0.5 * std::cos (kPi * a);
                for (int j = 0; j < 3; ++j) tgt[(size_t) j] = voicing[(size_t) j] + (nextVoicing[(size_t) j] - voicing[(size_t) j]) * g;
            }
        }
    }
    void processReverb (long long t, double tsec, double& rl, double& rr)
    {
        const int nv = revVoiceCount();
        const double Dh = trackL + 0.012 * fs;              // Harmonizer liest knapp hinter dem Pitch-Tracker
        const double rc = (double) t - Dh;
        const float m = midiAt (rc);
        if (m > 0) { leadAvg += 0.00002 * (m - leadAvg); lastLead = (int) std::lround (m); }
        std::array<double, kMaxRevVoices> tgt {}; std::array<int, kMaxRevVoices> step {};
        int chordNow = chordAt (tsec);
        if (chordNow < 0) chordNow = ctx.keyTonic * 2 + (ctx.keyMinor ? 1 : 0);
        if (nv == 3) revTargets (tsec, tgt, step);
        else
        {   // eine Stimme: Terz drüber zur Melodie
            const int ln = lastLead > 0 ? lastLead : 62;
            const int h = roleNote (ln, rThirdUp, chordNow, ctx.keyTonic, ctx.keyMinor);
            tgt[0] = h; step[0] = h;
            double tc; int nc;
            const double glide = std::max (0.05, (double) rp.glide) * (rp.character == 2 ? 2.5 : 1.0);
            if (nextChange (tsec, tc, nc) && nc >= 0)
            {
                const double start = tc - glide - (rp.future ? 0.5 * 60.0 / std::max (40.0, ctx.bpm) : 0.0);
                if (tsec >= start)
                {
                    const double a = std::clamp ((tsec - start) / std::max (1e-3, tc - start), 0.0, 1.0), g = 0.5 - 0.5 * std::cos (kPi * a);
                    tgt[0] = h + (roleNote (ln, rThirdUp, nc, ctx.keyTonic, ctx.keyMinor) - h) * g;
                }
            }
        }
        // Instanz-Wechsel beim Akkordwechsel: der neue Abschnitt bekommt einen frischen Hall, der alte folgt den Akkorden
        if (chordNow != feedChord)
        {
            feedChord = chordNow; curInst = 1 - curInst;
            for (int j = 0; j < nv; ++j) { auto& in = rvoice[(size_t) j].inst[(size_t) curInst]; in.own[(size_t) j] = step[(size_t) j]; }
        }
        const double rt = 1.2 + 4.0 * rp.size;
        double sumL = 0, sumR = 0;
        for (int j = 0; j < nv; ++j)
        {
            auto& v = rvoice[(size_t) j];
            double x = 0;
            if (m > 0) x = v.rd.process (hist, t, rc, [this] (double p) { return (double) midiAt (p); }, step[(size_t) j] - std::lround (m), false);
            else v.rd.process (hist, t, rc, [this] (double p) { return (double) midiAt (p); }, 0.0, false);
            x = rLp.process (rHp.process (x, 0), 0) * (nv == 3 ? 0.6 : 1.0);
            double vl = 0, vr = 0;
            for (int ii = 0; ii < 2; ++ii)
            {
                auto& in = v.inst[(size_t) ii];
                const bool feed = ii == curInst;
                if (configuredRt != rt) in.verb.configureCustom (1.0 + 0.5 * rp.size, rt, 6500.0, 18.0, 0.7, 1.0, 0.25);
                double l = 0, r = 0;
                const double xin = feed ? x : 0.0;
                in.verb.process (xin, xin, 2, l, r, 1.0, 0.0);
                // Ausklang auf den aktuellen Akkord bringen (formant-erhaltend, nur wenn nötig)
                const double sh = feed && std::abs (tgt[(size_t) j] - in.own[(size_t) j]) < 1e-3 ? 0.0 : tgt[(size_t) j] - in.own[(size_t) j];
                const bool needPv = std::abs (sh) > 0.01;
                in.shiftMix += ((needPv ? 1.0 : 0.0) - in.shiftMix) * 0.002;
                double ol = l, orr = r;
                if (in.shiftMix > 0.001 || needPv)
                {
                    const double pl = in.pv[0].process (l, sh), pr = in.pv[1].process (r, sh);
                    in.bypass[0].push (l); in.bypass[1].push (r);
                    const double bl = in.bypass[0].readInt (PvShifter::F), br = in.bypass[1].readInt (PvShifter::F);
                    ol = bl * (1 - in.shiftMix) + pl * in.shiftMix; orr = br * (1 - in.shiftMix) + pr * in.shiftMix;
                }
                else { in.bypass[0].push (l); in.bypass[1].push (r); ol = in.bypass[0].readInt (PvShifter::F); orr = in.bypass[1].readInt (PvShifter::F); in.pv[0].pushOnly (l); in.pv[1].pushOnly (r); }
                vl += ol; vr += orr;
            }
            const double lv = 0.5 * (std::abs (vl) + std::abs (vr));
            met.rLevel[(size_t) j] = (float) (0.999 * met.rLevel[(size_t) j] + 0.001 * lv);
            met.rNote[(size_t) j] = (float) tgt[(size_t) j];
            if (rp.orbit)
            {
                const double ang = 2 * kPi * rp.orbitRate * tsec + j * 2.094;
                v.orbit.process (0.5 * (vl + vr), ang, sumL, sumR);
                sumL += 0.5 * (vl - vr) * 0.5; sumR -= 0.5 * (vl - vr) * 0.5;
            }
            else
            {
                const double pan = nv == 3 ? (j - 1) * 0.5 : 0.0;
                sumL += vl * (1.0 - std::max (0.0, pan)); sumR += vr * (1.0 + std::min (0.0, pan));
            }
        }
        configuredRt = rt;
        met.revVoices = nv;
        met.rAngle = (float) (2 * kPi * rp.orbitRate * tsec);
        rl += sumL * 2.5; rr += sumR * 2.5;
    }

    void updateMeters (long long, double tsec)
    {
        met.songTime = tsec; met.chord = chordAt (tsec); met.fromAra = ctx.nseg > 0 && ctx.playing; met.live = ! met.fromAra && liveChord >= 0;
        double tc; int nc;
        if (nextChange (tsec, tc, nc)) { met.nextChange = tc; met.nextChord = nc; } else { met.nextChange = -1; met.nextChord = -1; }
        for (int i = 0; i < 2 * kMaxRepeats; ++i) { met.dNote[(size_t) i] = dv[(size_t) i].note; met.dLevel[(size_t) i] = dv[(size_t) i].lvl; met.dAngle[(size_t) i] = dv[(size_t) i].angle; }
        const float m = midiAt ((double) hist.now() - trackL - 64);
        met.leadNote = m;
    }

    double fs = 48000; long long blockStart = 0; long long clock = 0;
    Context ctx; DelayParams dp; ReverbParams rp; Meters met;
    History hist; PitchTracker tracker; int trackL = 0;
    std::vector<float> pitch; int pStep = 64, pitchN = 1;
    std::array<DVoice, 2 * kMaxRepeats> dv;
    Biquad dHp[2], dLp[2], rHp, rLp;
    FFT fft;
    std::array<RVoice, kMaxRevVoices> rvoice;
    std::array<int, kMaxRevVoices> voicing { 59, 64, 67 }, nextVoicing { 59, 64, 67 };
    bool haveVoicing = false; int voicingChord = -2, nextChord = -2, feedChord = -3, curInst = 0; double nextAt = -1;
    double leadAvg = 62; int lastLead = -1;
    std::vector<float> scRing; int scPos = 0, scCnt = 0, liveQuiet = 0; chords::Decider liveDec; int liveChord = -1;
    double env = 0, duckA = 0, duckR = 0, dFade = 0, rFade = 0, configuredRt = -1;
    int dActive = 0, rActive = 0;
};
} // namespace km::hfx
