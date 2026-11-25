// KieseMusic Vocal Push – POP CHOIR
// Eine "Ooh/Aah"-Chorfläche aus echten Chor-Aufnahmen (ein Sample pro Halbton), die den Akkorden folgt:
//  * Akkorde: über ARA vom Chord Detector, sonst live aus dem Sidechain, sonst aus der Melodie in der gewählten Tonart
//  * 4 Stimmen: Grundton im Bass + 3 enge Oberstimmen mit weicher Stimmführung (kleinste Bewegung)
//  * lange Akkorde: nahtloses Weiterklingen durch überblendete Neueinsätze im Sample
//  * atmet leicht mit dem Gesang (lauter beim Singen, leiser in Pausen – aber nie ganz weg)
#pragma once
#include "KMDsp.h"
#include "KMCreative.h"
#include "KMChords.h"
#include "KMHarmonicFx.h"
#include <array>
#include <vector>
#include <memory>
#include <cmath>
#include <algorithm>

namespace km::choir
{
// ein Sample pro Halbton, Noten lo..hi, Stereo int16
struct Bank
{
    int lo = 41, hi = 72; double sr = 48000;
    std::vector<std::vector<int16_t>> L, R;
    bool valid() const { return ! L.empty() && L.size() == R.size() && (int) L.size() == hi - lo + 1; }
};

class PopChoir
{
public:
    struct Params { bool on = false; float gain = 0.7f, pan = 0.0f; };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        tracker.prepare (fs);
        scRing.assign ((size_t) (0.6 * fs), 0.0f);
        envA = timeCoef (250.0, fs); envR = timeCoef (1200.0, fs); fastA = timeCoef (10.0, fs); fastR = timeCoef (150.0, fs);
        reset();
    }
    void reset()
    {
        tracker.reset(); for (auto& l : lines) for (auto& p : l.pl) p.on = false;
        hist.fill (0.0); liveDec.reset(); liveChord = -1; scPos = scCnt = 0; liveQuiet = 0;
        curChord = -2; haveVoicing = false; env = 0; lvl = 0; fade = 0; quiet = 0; clock = 0; lastDecide = -1;
    }
    void setBank (std::shared_ptr<const Bank> b) { bank = std::move (b); }
    void setBlock (const hfx::Context& c, const Params& p) { ctx = c; prm = p; blockStart = clock; }
    bool active() const { return prm.on || fade > 1e-4; }
    int chordNow() const { return curChord; }

    inline void process (double lead, double sc, double& outL, double& outR)
    {
        const long long t = clock++;
        // Akkord-Quellen füttern (auch wenn stumm, damit der Akkord beim Einschalten schon stimmt)
        tracker.push (lead);
        scRing[(size_t) scPos] = (float) sc; scPos = (scPos + 1) % (int) scRing.size();
        if (++scCnt >= (int) (0.1 * fs)) { scCnt = 0; liveStep(); }
        if ((t & 63) == 0 && tracker.voiced)
        {   // Melodie-Töne sammeln (für Akkorde aus der Tonart), langsam vergessen
            const int pc = (((int) std::lround (69.0 + 12.0 * std::log2 (tracker.f0 / 440.0)) % 12) + 12) % 12;
            hist[(size_t) pc] += 1.0;
        }
        if ((t & 63) == 0) { const double k = std::exp (-64.0 / (1.6 * fs)); for (auto& h : hist) h *= k; }
        // Gesang -> Atmen der Fläche
        const double a = std::abs (lead);
        lvl += (a > lvl ? fastA : fastR) * (a - lvl);
        const double sing = std::min (1.0, lvl / 0.06);
        env += (sing > env ? envA : envR) * (sing - env);
        if (sing > 0.15) quiet = 0; else ++quiet;
        const bool alive = ctx.playing || quiet < (long long) (4.0 * fs);   // gestoppt + lange still -> ausblenden
        const double tgtF = (prm.on && alive && bank && bank->valid()) ? 1.0 : 0.0;
        fade += (tgtF - fade) * (tgtF > fade ? 0.00012 : 0.00025);
        if (! bank || ! bank->valid() || fade <= 1e-5) { if (fade <= 1e-5) for (auto& l : lines) for (auto& p : l.pl) p.on = false; return; }

        if ((t & 255) == 0) updateChord (songTime (t));

        const double step = bank->sr / fs;
        double l = 0, r = 0;
        for (int j = 0; j < 4; ++j)
        {
            auto& ln = lines[(size_t) j];
            const double g = j == 0 ? 0.55 : 0.42;
            for (auto& p : ln.pl)
            {
                if (! p.on) continue;
                p.gain += (p.tgt > p.gain ? p.atk : p.rel) * (p.tgt - p.gain);
                if (p.tgt <= 0.0 && p.gain < 1e-4) { p.on = false; continue; }
                const int idx = std::clamp (p.note, bank->lo, bank->hi) - bank->lo;
                const auto& sl = bank->L[(size_t) idx]; const auto& sr = bank->R[(size_t) idx];
                const size_t k = (size_t) p.pos;
                if (k + 1 >= sl.size()) { p.on = false; continue; }
                const double fr = p.pos - (double) k;
                const double vl = (sl[k] + (sl[k + 1] - sl[k]) * fr) * (1.0 / 32768.0);
                const double vr = (sr[k] + (sr[k + 1] - sr[k]) * fr) * (1.0 / 32768.0);
                l += vl * p.gain * g; r += vr * p.gain * g;
                p.pos += step;
                // kurz vor dem Sample-Ende: unauffällig an früherer Stelle neu einsetzen (überblendet)
                if (p.tgt > 0.0 && ! p.handed && p.pos > (double) sl.size() - 1.3 * bank->sr)
                {
                    p.handed = true; p.tgt = 0.0; p.rel = timeCoef (550.0, fs);
                    start (ln, p.note, 0.8 + 0.6 * rnd01 (j), 450.0);
                }
            }
        }
        const double breathe = 0.6 + 0.4 * env;
        const double ang = (std::clamp ((double) prm.pan, -1.0, 1.0) * 0.5 + 0.5) * 0.5 * kPi;
        const double gl = std::cos (ang) * 1.4142, gr = std::sin (ang) * 1.4142;
        const double G = fade * breathe * prm.gain * 0.9;
        // Stereo-Bild bleibt erhalten, Pan verschiebt die Balance
        outL += l * G * gl; outR += r * G * gr;
    }

private:
    struct Player { bool on = false, handed = false; int note = 60; double pos = 0, gain = 0, tgt = 0, atk = 0.001, rel = 0.0001; };
    struct Line { std::array<Player, 4> pl; int note = -1; };

    double songTime (long long t) const { return ctx.playing ? ctx.t0 + (double) (t - blockStart) / fs : (double) t / fs; }
    double rnd01 (int j) { seed = seed * 1664525u + 1013904223u + (uint32_t) j; return (seed >> 8) / 16777216.0; }

    void start (Line& ln, int note, double offsetSec, double atkMs)
    {
        Player* s = &ln.pl[0];
        for (auto& p : ln.pl) if (! p.on) { s = &p; break; }
        if (s->on) for (auto& p : ln.pl) if (p.gain < s->gain) s = &p;      // alle belegt: leiseste ersetzen
        s->on = true; s->handed = false; s->note = note; s->pos = offsetSec * bank->sr; s->gain = 0; s->tgt = 1.0;
        s->atk = timeCoef (atkMs, fs); s->rel = timeCoef (700.0, fs);
    }

    int chordAt (double ts) const
    {
        for (int i = 0; i < ctx.nseg; ++i) if (ts >= ctx.segs[(size_t) i].s && ts < ctx.segs[(size_t) i].e) return ctx.segs[(size_t) i].chord;
        if (ctx.nseg > 0 && ctx.playing) return -1;
        return liveChord;
    }
    void liveStep()
    {
        const long long n = (long long) scRing.size(); const int st = scPos;
        auto get = [&] (long long k) -> double { return scRing[(size_t) ((st + (k % n) + n) % n)]; };
        const auto d = chords::analyzeWindow (get, n - (long long) (0.25 * fs), n, fs);
        if (! d.valid) { if (++liveQuiet > 30) liveChord = -1; return; }
        liveQuiet = 0;
        liveDec.step (d, 0, 0, [this] (long long, int c) { liveChord = c; });
    }
    // ohne Akkord-Info: passender leitereigener Dreiklang zur gesungenen Melodie (Wechsel nur auf halben Takten)
    int chordFromMelody (double ts)
    {
        const int tonic = ctx.keyTonic; const bool mnr = ctx.keyMinor;
        static const int maj[7] = { 0, 2, 4, 5, 7, 9, 11 }, mn[7] = { 0, 2, 3, 5, 7, 8, 10 };
        static const bool majQ[7] = { false, true, true, false, false, true, false }, mnQ[7] = { true, false, false, true, true, false, false };
        static const double priorMaj[7] = { 0.35, 0.05, 0.0, 0.25, 0.25, 0.2, -1 }, priorMin[7] = { 0.35, -1, 0.2, 0.25, 0.15, 0.2, 0.2 };
        double sum = 0; for (double h : hist) sum += h;
        const int fallback = tonic * 2 + (mnr ? 1 : 0);
        if (sum < 1.0) return curChord >= 0 ? curChord : fallback;
        const double beat = 60.0 / std::max (40.0, ctx.bpm);
        const long long halfBar = (long long) std::floor (ts / (2.0 * beat));
        if (halfBar == lastDecide && curChord >= 0) return curChord;
        lastDecide = halfBar;
        int best = fallback; double bs = -1e9;
        for (int d = 0; d < 7; ++d)
        {
            const double prior = (mnr ? priorMin : priorMaj)[d];
            if (prior < -0.5) continue;                              // verminderte Akkorde nicht als Fläche
            const int root = (tonic + (mnr ? mn : maj)[d]) % 12;
            const bool minor = (mnr ? mnQ : majQ)[d];
            const int third = (root + (minor ? 3 : 4)) % 12, fifth = (root + 7) % 12;
            double sc = (hist[(size_t) root] * 1.3 + hist[(size_t) third] + hist[(size_t) fifth] * 0.8) / sum + prior * 0.25;
            const int c = root * 2 + (minor ? 1 : 0);
            if (c == curChord) sc += 0.12;                           // nicht unnötig wechseln
            if (sc > bs) { bs = sc; best = c; }
        }
        return best;
    }
    void updateChord (double ts)
    {
        int c = chordAt (ts);
        if (c < 0) c = chordFromMelody (ts);
        if (c == curChord && haveVoicing) return;
        curChord = c;
        const auto pcs = hfx::chordPcs (c);
        // Oberstimmen: eng (innerhalb einer Oktave), um G3..E4, kleinste Bewegung zur vorigen Lage
        std::array<int, 3> best { 60, 64, 67 }; int bd = 1 << 30;
        for (int a = 55; a <= 72; ++a)
            for (int b = a + 1; b <= 72; ++b)
                for (int d = b + 1; d <= std::min (72, a + 12); ++d)
                {
                    const int pa = a % 12, pb = b % 12, pd = d % 12;
                    bool ok = true; for (int pc : pcs) if (pc != pa && pc != pb && pc != pd) ok = false;
                    if (! ok) continue;
                    const int cost = haveVoicing ? std::abs (a - voc[1]) + std::abs (b - voc[2]) + std::abs (d - voc[3]) : std::abs (b - 62) * 2 + (d - a);
                    if (cost < bd) { bd = cost; best = { a, b, d }; }
                }
        const int bass = 41 + ((pcs[0] - 41) % 12 + 12) % 12;         // Grundton F2..E3
        const std::array<int, 4> nv { bass, best[0], best[1], best[2] };
        for (int j = 0; j < 4; ++j)
        {
            auto& ln = lines[(size_t) j];
            if (ln.note == nv[(size_t) j] && haveVoicing) continue;
            for (auto& p : ln.pl) if (p.on) { p.tgt = 0.0; p.rel = timeCoef (650.0, fs); }
            ln.note = nv[(size_t) j];
            start (ln, ln.note, 0.25 + 0.15 * j + 0.3 * rnd01 (j), 260.0);
        }
        voc = nv; haveVoicing = true;
    }

    double fs = 48000; long long clock = 0, blockStart = 0, quiet = 0, lastDecide = -1;
    hfx::Context ctx; Params prm; std::shared_ptr<const Bank> bank;
    PitchTracker tracker; std::array<double, 12> hist {};
    std::vector<float> scRing; int scPos = 0, scCnt = 0, liveQuiet = 0; chords::Decider liveDec; int liveChord = -1;
    std::array<Line, 4> lines; std::array<int, 4> voc { 45, 60, 64, 67 };
    int curChord = -2; bool haveVoicing = false;
    double env = 0, lvl = 0, fade = 0, envA = 0, envR = 0, fastA = 0, fastR = 0;
    uint32_t seed = 12345u;
};
} // namespace km::choir
