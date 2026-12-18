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
#include "KMChordVerb.h"
#include "KMGlidePad.h"
#include <array>
#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

namespace km::hfx
{
constexpr int kMaxRepeats = 6;
constexpr int kMaxRevVoices = 6;

struct Seg { double s = 0, e = 0; int chord = -1; };
struct Context
{
    bool playing = false; double t0 = 0;              // Projektzeit am Blockanfang (s)
    int nseg = 0; std::array<Seg, 32> segs {};        // Akkorde rund um die Abspielposition (ARA)
    int keyTonic = 4; bool keyMinor = true;           // Rückfall: Tonart
    double bpm = 120;
};
enum Role { rThirdUp = 0, rThirdDown, rFifthUp, rFifthDown, rOctUp, rOctDown, rRoot, rCount };
struct DelayParams { bool on = false; float mix = 0.35f, fb = 0.5f, duck = 0.4f, orbitRate = 0.08f, hp = 220.0f, lp = 7000.0f; int divL = 2, divR = 1, mode = 1, roleL = rThirdUp, roleR = rFifthDown, octaves = 1; bool orbit = false; };
// voicing: 0 Dreiklang, 1 großer Akkord (Chor über ~2 Oktaven); algo: 0 Warm Hall, 1 Silk Plate, 2 Cathedral, 3 Silk Hall, 4 Velvet Plate, 5 Pad (Vocoder-Fläche)
struct ReverbParams { bool on = false; float mix = 0.4f, size = 0.6f, glide = 0.35f, duck = 0.3f, orbitRate = 0.12f, hp = 90.0f, lp = 16000.0f, eqLoF = 150.0f, eqLoG = 0.0f, eqMiF = 1000.0f, eqMiG = 0.0f, eqHiF = 7000.0f, eqHiG = 0.0f;
                      int voicing = 0, character = 0, algo = 0; bool future = false, orbit = false, tailGlide = true;
                      float vocal = 1.0f, synth = 0.0f; };   // Pegel: Stimm-Hall / Synth-Glide (GLIDE PAD)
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
        hist.prepare ((int) (9.0 * fs)); pad.prepare (fs); gpad.prepare (fs); padSize = -1;
        tracker.prepare (fs); trackL = tracker.lookaheadSamples();
        pStep = 64; pitchN = (int) (9.0 * fs / pStep) + 4; pitch.assign ((size_t) pitchN, 0.0f);
        for (auto& v : dv) { v.rd.fsN = fs; v.orbit.prepare (fs); }
        setFilters (dHp, dLp, 220.0, 7000.0, dFilt); setFilters (rHp, rLp, 90.0, 16000.0, rFilt); eqCache.fill (-1.0f); setEq(); toneAlgo = -1;
        for (auto& rv : rvoice)
        {
            rv.rd.fsN = fs; rv.orbit.prepare (fs);
            for (auto& in : rv.inst) { in.hall.prepare (fs); in.plate.prepare (fs); in.sh[0].prepare (fs); in.sh[1].prepare (fs); }
        }
        scRing.assign ((size_t) (0.6 * fs), 0.0f);
        duckA = timeCoef (8.0, fs); duckR = timeCoef (250.0, fs);
        reset();
    }
    void reset()
    {
        hist.reset(); pad.reset(); gpad.reset(); padHave = false; padChord = -2; padNextChord = -2; tracker.reset(); std::fill (pitch.begin(), pitch.end(), 0.0f);
        for (auto& v : dv) { v.rd.reset(); v.orbit.reset(); }
        for (auto& rv : rvoice) { rv.rd.reset(); rv.orbit.reset(); for (auto& in : rv.inst) { in.hall.reset(); in.plate.reset(); in.sh[0].reset(); in.sh[1].reset(); in.own.fill (0); } }
        for (int s = 0; s < 2; ++s) { dHp[s].reset(); dLp[s].reset(); rHp[s].reset(); rLp[s].reset(); for (auto& t : tone) t[s].reset(); } for (auto& e : eq) e.reset();
        liveDec.reset(); liveChord = -1; scPos = 0; scCnt = 0; env = 0; voicing.fill (0); haveVoicing = false; voicingN = 0; voicingChord = -2; nextChord = -2; feedChord = -3; curInst = 0; leadAvg = 62; lastLead = -1;
        clock = 0;
    }
    int latencySamples() const { return 0; }   // Effekte (Delay/Hall) brauchen keine Ausrichtung

    void setBlock (const Context& c, const DelayParams& d, const ReverbParams& r) { ctx = c; dp = d; rp = r; blockStart = hist.now(); setFilters (dHp, dLp, dp.hp, dp.lp, dFilt); setEq(); }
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
    // Hall-Instanz pro Stimme (A/B im Wechsel): eigener Hall + weicher Tonhöhen-Versatz für die Fahne
    struct RInst { cverb::LushHall hall; cverb::SilkPlate plate; std::array<cverb::GrainShifter, 2> sh; std::array<int, kMaxRevVoices> own {}; };
    struct RVoice { PsolaReader rd; OrbitPlacer orbit; std::array<RInst, 2> inst; };
    using Voicing = std::array<int, kMaxRevVoices>;

    int revVoiceCount() const { return rp.voicing == 1 ? 6 : 3; }
    static int pcOf (int n) { return ((n % 12) + 12) % 12; }
    static int nearestPc (int pc, int ref, int range = 7) { int best = ref, bd = 99; for (int m = ref - range; m <= ref + range; ++m) if (pcOf (m) == pc && std::abs (m - ref) < bd) { bd = std::abs (m - ref); best = m; } return best; }
    // Stimmführung: neue Lage aus der alten (kleinste Gesamtbewegung, vollständiger Akkord)
    Voicing leadVoices (int chord, const Voicing& prev, bool havePrev, int center) const
    {
        const auto pcs = chordPcs (chord);
        Voicing out {}; out.fill (0);
        if (rp.voicing == 1)
        {   // großer Akkord: Grundton tief, Quinte, Grundton, Terz, Quinte, Grundton hoch (rund 2 Oktaven, wie ein Chor)
            if (! havePrev || rp.character == 1)
            {
                const int root = center - pcOf (center - pcs[0]);
                const int third = pcOf (pcs[1] - pcs[0]), fifth = pcOf (pcs[2] - pcs[0]);
                out = { root - 12, root - 12 + fifth, root, root + third, root + fifth, root + 12 };
                return out;
            }
            for (int j = 0; j < 6; ++j) { int best = prev[(size_t) j], bd = 99; for (int pc : pcs) { const int n = nearestPc (pc, prev[(size_t) j], 6); if (std::abs (n - prev[(size_t) j]) < bd) { bd = std::abs (n - prev[(size_t) j]); best = n; } } out[(size_t) j] = best; }
            // jeder Akkordton muss vorkommen (sonst klingt es leer): fehlenden Ton der nächstgelegenen Stimme geben
            for (int pc : pcs)
            {
                bool has = false; for (int j = 0; j < 6; ++j) if (pcOf (out[(size_t) j]) == pc) has = true;
                if (has) continue;
                int bj = -1, bd = 99;
                for (int j = 0; j < 6; ++j)
                {
                    int cnt = 0; for (int k = 0; k < 6; ++k) if (pcOf (out[(size_t) k]) == pcOf (out[(size_t) j])) ++cnt;
                    if (cnt < 2) continue;
                    const int n = nearestPc (pc, out[(size_t) j], 6);
                    if (std::abs (n - out[(size_t) j]) < bd) { bd = std::abs (n - out[(size_t) j]); bj = j; }
                }
                if (bj >= 0) out[(size_t) bj] = nearestPc (pc, out[(size_t) bj], 6);
            }
            std::sort (out.begin(), out.begin() + 6);
            return out;
        }
        if (rp.character == 1)
        {   // EPIC: weite Lage – Grundton tief, Quinte, Terz eine Oktave höher
            const int base = center - 12 - pcOf (center - 12 - pcs[0]);
            out[0] = base; out[1] = base + 7; out[2] = base + 12 + pcOf (pcs[1] - pcs[0]); return out;
        }
        if (! havePrev) { for (int j = 0; j < 3; ++j) out[(size_t) j] = nearestPc (pcs[(size_t) j], center + (j - 1) * 4); std::sort (out.begin(), out.begin() + 3); return out; }
        static const int perms[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
        int bc = 1 << 30;
        for (auto& pm : perms)
        {
            std::array<int, 3> o {}; int cost = 0;
            for (int j = 0; j < 3; ++j) { o[(size_t) j] = nearestPc (pcs[(size_t) pm[j]], prev[(size_t) j]); cost += std::abs (o[(size_t) j] - prev[(size_t) j]); }
            if (cost < bc) { bc = cost; out[0] = o[0]; out[1] = o[1]; out[2] = o[2]; }
        }
        return out;
    }
    // GLIDE PAD: eigene Stimmführung (Bass + 4 enge Oberstimmen, kleinste Bewegung, vollständiger Akkord)
    using PadVoicing = std::array<int, cverb::GlidePad::kVoices>;
    static PadVoicing padLead (int chord, const PadVoicing& prev, bool first)
    {
        const auto pcs = chordPcs (chord);
        PadVoicing v = prev;
        int b = 38; while (pcOf (b) != pcs[0]) ++b;
        if (! first && std::abs (b + 12 - prev[0]) < std::abs (b - prev[0]) && b + 12 <= 50) b += 12;
        v[0] = b;
        std::array<std::array<int, 8>, 4> cand {}; std::array<int, 4> nc {};
        for (int j = 0; j < 4; ++j)
        {
            const int ref = first ? 62 + j * 4 : prev[(size_t) j + 1];
            for (int m = ref - 6; m <= ref + 6; ++m) for (int pc : pcs) if (pcOf (m) == pc && nc[(size_t) j] < 8) cand[(size_t) j][(size_t) nc[(size_t) j]++] = m;
        }
        int best = 1 << 30;
        for (int i0 = 0; i0 < nc[0]; ++i0) for (int i1 = 0; i1 < nc[1]; ++i1) for (int i2 = 0; i2 < nc[2]; ++i2) for (int i3 = 0; i3 < nc[3]; ++i3)
        {
            const int nn[4] = { cand[0][(size_t) i0], cand[1][(size_t) i1], cand[2][(size_t) i2], cand[3][(size_t) i3] };
            if (! (nn[0] < nn[1] && nn[1] < nn[2] && nn[2] < nn[3]) || nn[3] - nn[0] > 14) continue;
            bool has[3] = { false, false, false };
            for (int n : nn) for (int k = 0; k < 3; ++k) if (pcOf (n) == pcs[(size_t) k]) has[k] = true;
            if (! (has[0] && has[1] && has[2])) continue;
            int cost = 0;
            for (int j = 0; j < 4; ++j) cost += std::abs (nn[j] - (first ? 62 + j * 4 : prev[(size_t) j + 1])) * (first ? 1 : 3);
            if (first) cost += std::abs ((nn[0] + nn[3]) / 2 - 66);
            if (cost < best) { best = cost; for (int j = 0; j < 4; ++j) v[(size_t) j + 1] = nn[j]; }
        }
        return v;
    }
    // Zieltöne des GLIDE PAD zur Zeit ts: weiche S-Kurve, kommt beim neuen Akkord an
    void padTargets (double ts, std::array<double, cverb::GlidePad::kVoices>& n)
    {
        int cur = chordAt (ts);
        if (cur < 0) cur = ctx.keyTonic * 2 + (ctx.keyMinor ? 1 : 0);
        if (cur != padChord) { padV = padLead (cur, padV, ! padHave); padHave = true; padChord = cur; }
        for (int j = 0; j < cverb::GlidePad::kVoices; ++j) n[(size_t) j] = padV[(size_t) j] + (j == 0 ? 12 : 0);
        double tc; int nc;
        if (nextChange (ts, tc, nc) && nc >= 0 && nc != cur)
        {
            const double start = tc - glideSecs() - leadIn(), end = tc - leadIn();
            if (ts >= start)
            {
                if (padNextChord != nc || std::abs (padNextAt - tc) > 1e-3) { padNext = padLead (nc, padV, false); padNextChord = nc; padNextAt = tc; }
                double a = std::clamp ((ts - start) / std::max (1e-3, end - start), 0.0, 1.0);
                a = a * a * (3 - 2 * a); a = a * a * (3 - 2 * a);
                for (int j = 0; j < cverb::GlidePad::kVoices; ++j) n[(size_t) j] += (padNext[(size_t) j] - padV[(size_t) j]) * a;
            }
        }
    }
    double glideSecs() const { return std::max (0.05, (double) rp.glide) * (rp.character == 2 ? 2.5 : 1.0); }
    double leadIn() const { return rp.future ? 0.5 * 60.0 / std::max (40.0, ctx.bpm) : 0.0; }
    // Ziel-Noten zur Zeit ts (Glide kommt beim neuen Akkord an)
    void revTargets (double ts, int nv, std::array<double, kMaxRevVoices>& tgt, Voicing& step, bool& gliding)
    {
        int cur = chordAt (ts);
        if (cur < 0) cur = ctx.keyTonic * 2 + (ctx.keyMinor ? 1 : 0);      // ohne Akkord-Info: Grundakkord der Tonart
        if (cur != voicingChord || nv != voicingN)
        {
            const bool keep = haveVoicing && nv == voicingN;
            voicing = leadVoices (cur, voicing, keep, (int) std::lround (leadAvg));
            haveVoicing = true; voicingChord = cur; voicingN = nv;
        }
        gliding = false;
        for (int j = 0; j < nv; ++j) { tgt[(size_t) j] = voicing[(size_t) j]; step[(size_t) j] = voicing[(size_t) j]; }
        double tc; int nc;
        if (nextChange (ts, tc, nc) && nc >= 0)
        {
            const double start = tc - glideSecs() - leadIn();
            if (ts >= start)
            {
                if (nextChord != nc || std::abs (nextAt - tc) > 1e-3) { nextVoicing = leadVoices (nc, voicing, true, (int) std::lround (leadAvg)); nextChord = nc; nextAt = tc; }
                const double end = tc - leadIn();
                const double a = std::clamp ((ts - start) / std::max (1e-3, end - start), 0.0, 1.0), g = 0.5 - 0.5 * std::cos (kPi * a);
                for (int j = 0; j < nv; ++j) tgt[(size_t) j] = voicing[(size_t) j] + (nextVoicing[(size_t) j] - voicing[(size_t) j]) * g;
                gliding = true;
            }
        }
    }
    void processReverb (long long t, double tsec, double& rl, double& rr)
    {
        const int nv = revVoiceCount();
        // Stimme erst lesen, wenn ihre Tonhöhe sicher bekannt ist (ca. 45 ms = natürliches Predelay):
        // mit "geschätzter" Tonhöhe klingen die Harmonie-Stimmen blechern
        const double rc = (double) t - (trackL + 0.004 * fs);
        auto held = [this] (double p) { return (double) midiAt (p); };
        const float m = (float) held (rc);
        if (m > 0) { leadAvg += 0.00002 * (m - leadAvg); lastLead = (int) std::lround (m); }
        std::array<double, kMaxRevVoices> tgt {}; Voicing step {}; bool gliding = false;
        revTargets (tsec, nv, tgt, step, gliding);
        int chordNow = chordAt (tsec);
        if (chordNow < 0) chordNow = ctx.keyTonic * 2 + (ctx.keyMinor ? 1 : 0);
        // Instanz-Wechsel: der neue Abschnitt bekommt einen frischen Hall
        //   tailGlide: Wechsel beim Akkord, die alte Fahne gleitet mit und bleibt im neuen Akkord
        //   sonst:     Wechsel beim Glide-Start, die alte Fahne klingt zügig aus, der neue Akkord blüht auf
        const int switchKey = rp.tailGlide ? chordNow : (gliding ? nextChord : chordNow);
        if (switchKey != feedChord)
        {
            feedChord = switchKey; curInst = 1 - curInst;
            for (int j = 0; j < kMaxRevVoices; ++j)
            {
                auto& v = rvoice[(size_t) j];
                v.inst[(size_t) curInst].own[(size_t) j] = step[(size_t) j];
                v.inst[(size_t) curInst].hall.setRelease (1.0); v.inst[(size_t) curInst].plate.setRelease (1.0);
                if (! rp.tailGlide) { v.inst[(size_t) (1 - curInst)].hall.setRelease (0.22); v.inst[(size_t) (1 - curInst)].plate.setRelease (0.22); }
            }
        }
        const int algo = std::clamp (rp.algo, 0, 5);
        const bool padAlgo = algo == 5;
        if (padAlgo) pad.analyse (hist.at (rc));
        if (algo != toneAlgo) setTone (algo);
        const double sz = rp.size;
        const bool plateAlgo = algo == 1 || algo == 4;
        const double rt = algo == 5 ? 3.5 + 4.0 * sz : algo == 2 ? 3.0 + 4.5 * sz : algo == 1 ? 1.2 + 2.8 * sz : algo == 3 ? 2.2 + 3.0 * sz : algo == 4 ? 2.4 + 3.2 * sz : 1.5 + 3.5 * sz;
        const double hf = algo == 5 ? 0.42 : algo == 2 ? 0.38 : algo == 1 ? 0.62 : algo == 3 ? 0.55 : algo == 4 ? 0.7 : 0.45;
        static const double detune[6] = { -0.06, 0.05, -0.035, 0.07, -0.05, 0.03 };
        static const double offMs[6] = { 0.0, 13.0, 6.0, 21.0, 9.0, 17.0 };
        const bool choir = nv == 6;
        double sumL = 0, sumR = 0;
        for (int j = 0; j < nv; ++j)
        {
            auto& v = rvoice[(size_t) j];
            // Stimme singen (PSOLA, Klangfarbe bleibt); ohne Fahnen-Glide gleitet die Stimme selbst
            const double note = rp.tailGlide ? (double) step[(size_t) j] : tgt[(size_t) j];
            const double rcj = rc - (choir ? offMs[j] * 0.001 * fs : 0.0);
            const double mj = held (rcj);
            double x = 0;
            const double det = choir ? detune[j] : 0.0;
            if (mj > 0) x = v.rd.process (hist, t, rcj, held, note - mj + det, ! rp.tailGlide);
            else v.rd.process (hist, t, rcj, held, 0.0, false);
            x *= choir ? 0.42 : 0.6;
            double direct = 0;
            if (padAlgo)
            {   // Synth-Fläche, von der Stimme geformt; etwas Original-Stimme für die Natürlichkeit
                const double pv = pad.voice (j, tgt[(size_t) j] + det) * (choir ? 0.42 : 0.6) + pad.hissOut() * (choir ? 0.12 : 0.2);
                x = 0.18 * x + pv;
                direct = 0.55 * pv;
            }
            double vl = direct, vr = direct;
            for (int ii = 0; ii < 2; ++ii)
            {
                auto& in = v.inst[(size_t) ii];
                const bool feed = ii == curInst;
                const double xin = feed ? x : 0.0;
                if (plateAlgo) in.plate.configure (algo == 4 ? 0.85 + 0.15 * sz : sz, rt, hf);
                else { in.hall.configure (algo == 5 ? 0.85 + 0.15 * sz : algo == 2 ? 0.75 + 0.25 * sz : algo == 3 ? 0.7 + 0.3 * sz : sz, rt, hf, algo == 5 ? 1.8 : algo == 2 ? 1.4 : algo == 3 ? 1.6 : 1.0); in.hall.setEarly (algo == 3 || algo == 5 ? 0.08 : 0.35); }
                if (! feed && (plateAlgo ? in.plate.level : in.hall.level) < 1e-7) continue;   // still: nichts zu rechnen
                double l = 0, r = 0;
                if (plateAlgo) in.plate.process (xin, xin, l, r); else in.hall.process (xin, xin, l, r);
                if (rp.tailGlide)
                {   // Fahne auf den aktuellen Akkord bringen (weicher Versatz, nur wenn nötig)
                    const double shf = tgt[(size_t) j] - in.own[(size_t) j];
                    l = in.sh[0].process (l, shf); r = in.sh[1].process (r, shf);
                }
                vl += l; vr += r;
            }
            const double lv = 0.5 * (std::abs (vl) + std::abs (vr));
            met.rLevel[(size_t) j] = (float) (0.999 * met.rLevel[(size_t) j] + 0.001 * lv);
            met.rNote[(size_t) j] = (float) tgt[(size_t) j];
            if (rp.orbit)
            {
                const double ang = 2 * kPi * rp.orbitRate * tsec + j * 2 * kPi / nv;
                v.orbit.process (0.5 * (vl + vr), ang, sumL, sumR);
                sumL += 0.25 * (vl - vr); sumR -= 0.25 * (vl - vr);
            }
            else
            {
                const double pan = nv > 1 ? (2.0 * j / (nv - 1) - 1.0) * (choir ? 0.7 : 0.5) : 0.0;
                sumL += vl * (1.0 - std::max (0.0, pan)); sumR += vr * (1.0 + std::min (0.0, pan));
            }
        }
        // Pegel Stimm-Hall, dazu der Synth-Glide (GLIDE PAD) – geht danach mit durch EQ und Klangfarbe
        sumL *= rp.vocal; sumR *= rp.vocal;
        if (rp.synth > 0.001f || gpad.active())
        {
            if (std::abs (rp.size - padSize) > 1.0e-3f) { padSize = rp.size; gpad.setSize (padSize); }
            std::array<double, cverb::GlidePad::kVoices> pn {};
            padTargets (tsec, pn);
            double pl = 0, pr = 0;
            gpad.process (hist.at (rc), pn, pl, pr);
            sumL += kPadGain * rp.synth * pl; sumR += kPadGain * rp.synth * pr;
        }
        for (int j = nv; j < kMaxRevVoices; ++j) met.rLevel[(size_t) j] *= 0.99f;
        met.revVoices = nv;
        met.rAngle = (float) (2 * kPi * rp.orbitRate * tsec);
        for (int b = 0; b < 3; ++b) { sumL = eq[b].process (sumL, 0); sumR = eq[b].process (sumR, 1); }   // EQ des Nutzers
        for (int b = 0; b < 4; ++b) { sumL = tone[b][0].process (sumL, 0); sumR = tone[b][1].process (sumR, 0); }
        static const double algoGain[6] = { 1.15, 0.6, 1.0, 1.15, 0.6, 1.0 };
        const double outGain = (choir ? 2.2 : 2.6) * algoGain[algo];
        rl += sumL * outGain; rr += sumR * outGain;
    }
    // Klangfarbe je Hall-Typ (an die Referenzen angelehnt)
    void setTone (int algo)
    {
        toneAlgo = algo;
        for (int c = 0; c < 2; ++c)
        {
            if (algo == 3)        // SILK HALL: fast neutral, sanft abfallende Höhen (seidig, warm, kein Glanz-Klirren)
            { tone[0][c].lowShelf (fs, 150.0, -3.0); tone[1][c].peak (fs, 3000.0, 0.9, -6.0); tone[2][c].highShelf (fs, 6000.0, -3.5); tone[3][c].peak (fs, 1000.0, 1.0, 0.0); }
            else if (algo == 4)   // VELVET PLATE: voller Bass, entschlammt bei 400 Hz, weich bei 3 kHz, Luft oben
            { tone[0][c].lowShelf (fs, 130.0, 4.0); tone[1][c].peak (fs, 420.0, 0.9, -5.0); tone[2][c].peak (fs, 3200.0, 1.2, -9.0); tone[3][c].peak (fs, 6500.0, 0.8, 4.0); }
            else if (algo == 5)   // PAD: warm und weich, Glanz oben dezent
            { tone[0][c].lowShelf (fs, 160.0, -7.0); tone[1][c].peak (fs, 2800.0, 0.8, -2.0); tone[2][c].highShelf (fs, 9000.0, 2.0); tone[3][c].peak (fs, 1000.0, 1.0, 0.0); }
            else                  // WARM HALL / CATHEDRAL: Präsenz bei 3 kHz zurück (sonst "blechern"), sanfte Höhen
            { tone[0][c].lowShelf (fs, 150.0, -2.0); tone[1][c].peak (fs, 3200.0, 1.0, -5.0); tone[2][c].highShelf (fs, 8000.0, -3.5); tone[3][c].peak (fs, 1000.0, 1.0, 0.0); }
        }
    }
    // 3-Band-EQ des Halls (Tiefen-Shelf, Mitten-Glocke, Höhen-Shelf), nur bei Änderung neu berechnen
    void setEq()
    {
        const std::array<float, 6> v { rp.eqLoF, rp.eqLoG, rp.eqMiF, rp.eqMiG, rp.eqHiF, rp.eqHiG };
        if (v == eqCache) return;
        eqCache = v;
        eq[0].lowShelf (fs, std::clamp ((double) rp.eqLoF, 30.0, 1000.0), rp.eqLoG);
        eq[1].peak (fs, std::clamp ((double) rp.eqMiF, 150.0, 10000.0), 0.9, rp.eqMiG);
        eq[2].highShelf (fs, std::clamp ((double) rp.eqHiF, 1000.0, 18000.0), rp.eqHiG);
    }
    // Hoch-/Tiefpass nur neu berechnen, wenn sich die Frequenz ändert
    void setFilters (Biquad* hp, Biquad* lp, double h, double l, std::array<double, 2>& cache)
    {
        if (std::abs (cache[0] - h) < 0.5 && std::abs (cache[1] - l) < 0.5) return;
        cache = { h, l };
        for (int s = 0; s < 2; ++s) { hp[s].highPass (fs, std::clamp (h, 20.0, 2000.0)); lp[s].lowPass (fs, std::clamp (l, 1500.0, 20000.0)); }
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
    Biquad dHp[2], dLp[2], rHp[2], rLp[2], tone[4][2]; int toneAlgo = -1; cverb::PadVocoder pad; Biquad eq[3]; std::array<float, 6> eqCache { -1, -1, -1, -1, -1, -1 }; std::array<double, 2> dFilt { -1, -1 }, rFilt { -1, -1 };
    std::array<RVoice, kMaxRevVoices> rvoice;
    Voicing voicing { 59, 64, 67, 0, 0, 0 }, nextVoicing { 59, 64, 67, 0, 0, 0 };
    bool haveVoicing = false; int voicingN = 0; int voicingChord = -2, nextChord = -2, feedChord = -3, curInst = 0; double nextAt = -1;
    double leadAvg = 62; int lastLead = -1;
    cverb::GlidePad gpad; float padSize = -1.0f; static constexpr double kPadGain = 0.178;
    PadVoicing padV { 45, 61, 64, 69, 73 }, padNext { 45, 61, 64, 69, 73 }; int padChord = -2, padNextChord = -2; double padNextAt = -1; bool padHave = false;
    std::vector<float> scRing; int scPos = 0, scCnt = 0, liveQuiet = 0; chords::Decider liveDec; int liveChord = -1;
    double env = 0, duckA = 0, duckR = 0, dFade = 0, rFade = 0;
    int dActive = 0, rActive = 0;
};
} // namespace km::hfx
