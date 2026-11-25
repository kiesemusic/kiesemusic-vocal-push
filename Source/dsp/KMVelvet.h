// VELVET – wahrnehmungsbasierter Vocal-Kompressor (Prototyp)
// Regelt nach wahrgenommener Präsenz statt Pegel, behandelt Vokale / Zischlaute / Atmer / Konsonanten-Anfänge
// unterschiedlich, erhält die Phrasendynamik teilweise und berechnet eine weiche Gain-Kurve mit 20 ms Vorausschau.
// Dazu: Low-End-Dynamic-EQ VOR der Regelung (stimmabhängig: tiefe Männerstimmen werden eingebettet, energische
// Frauenstimmen behalten ihren Body) und eine Resonanz-Reduktion in den Höhen, die mit der Stärke zunimmt.
#pragma once
#include "KMDsp.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace km
{
class Velvet
{
public:
    // front: wie konstant/präsent vorne (PUSH-Regler) · emotion: wie viel Phrasendynamik bleibt · silk: Härte-Zähmung + Glanz
    float front = 0.5f, emotion = 0.6f, silk = 0.6f;
    // PUSH-Regler (0..1) -> Front/Emotion (50 % = Abstimmung "mehr FRONT")
    void setAmount (double a)
    {
        a = std::clamp (a, 0.0, 1.0); amt = a;
        static const double tb[5] = { 3.2, 4.45, 3.2, 3.6, 3.9 };            // gleich laut wie PUSH (gemessen)
        const double x = a * 4.0; const int i0 = std::min (3, (int) x);
        mkUp = tb[i0] + (tb[i0 + 1] - tb[i0]) * (x - i0);
        front   = (float) (a <= 0.5 ? 0.1 + 1.5 * a : 0.85 + 0.3 * (a - 0.5));
        emotion = (float) std::clamp (0.6 - 0.5 * a, 0.1, 0.6);
    }

    void prepare (double f)
    {
        fs = f;
        hop = std::max (1, (int) std::lround (0.005 * fs));
        win = 4 * hop;                 // 20 ms Analysefenster = Vorausschau
        look = win;
        for (auto& d : dl) { d.assign ((size_t) look + 1, 0.0); }
        ana.assign ((size_t) win, 0.0); kw.assign ((size_t) win, 0.0);
        dp = 0; ap = 0; cnt = 0;
        kHp.highPass (fs, 100.0); kSh.highShelf (fs, 1500.0, 4.0);
        hfHp.highPass (fs, 5000.0);
        hsBp1.highPass (fs, 2500.0); hsBp2.lowPass (fs, 5000.0);
        for (int c = 0; c < 2; ++c) { airHp[c].highPass (fs, 3500.0); eq[c].peak (fs, 3400.0, 1.2, 0.0); lowEq[c].peak (fs, 200.0, 0.9, 0.0); }
        lowBp1.highPass (fs, 90.0); lowBp2.lowPass (fs, 320.0); lowAcc = 0.0; lowCut = 0.0; f0Hz = 0.0; f0Sm = 0.0;
        dec = std::max (1, (int) std::lround (fs / 12000.0));
        for (int b = 0; b < kRes; ++b)
        {
            const double fc = kResF[b];
            resDet[b].bandPass (fs, fc, 4.0); resAcc[b] = 0.0; resLvl[b] = -100.0; resCut[b] = 0.0;
            for (int c = 0; c < 2; ++c) resEq[b][c].peak (fs, fc, 4.0, 0.0);
        }
        Lp = -24.0; Lg = -24.0; lastVoicedG = 0.0; gt = 0.0; g1 = g2 = 0.0; LsPrev[0] = LsPrev[1] = -80.0;
        onsetLeft = 0; cutDb = 0.0; pkEnv = 0.0; hfAcc = totAcc = hsAcc = 0.0;
        pkA = timeCoef (0.3, fs); pkR = timeCoef (60.0, fs);
        cls = 4;
    }
    int latencySamples() const { return look; }

    inline void process (double& l, double& r)
    {
        // --- Low-End-Dynamic-EQ vor der Regelung (Wert kommt aus der Analyse des letzten 5-ms-Bilds)
        if (lowCut < -0.01) { l = lowEq[0].process (l, 0); r = lowEq[1].process (r, 0); }
        // --- Analyse (auf dem unverzögerten Signal = 20 ms Zukunft relativ zur Ausgabe)
        const double m = 0.5 * (l + r);
        { const double lb = lowBp2.process (lowBp1.process (m, 0), 0); lowAcc += lb * lb; }
        for (int b = 0; b < kRes; ++b) { const double v = resDet[b].process (m, 0); resAcc[b] += v * v; }
        const double k = kSh.process (kHp.process (m, 0), 0);
        const double h = hfHp.process (m, 0);
        const double hs = hsBp2.process (hsBp1.process (m, 0), 0);
        ana[(size_t) ap] = m; kw[(size_t) ap] = k; ap = (ap + 1) % win;
        hfAcc += h * h; totAcc += m * m; hsAcc += hs * hs;
        if (++cnt >= hop) { cnt = 0; frame(); }

        // --- weiche Gain-Kurve (zwei kaskadierte Glätter = keine Knicke, kein Pumpen)
        g1 += smC * (gt - g1);
        g2 += smC * (g1 - g2);

        // --- Ausgabe: verzögertes Signal
        double ol = dl[0][(size_t) dp], orr = dl[1][(size_t) dp];
        dl[0][(size_t) dp] = l; dl[1][(size_t) dp] = r; dp = (dp + 1) % (look + 1);
        const double g = dbToGain (g2 + mkUp);
        ol *= g; orr *= g;
        // kleiner Klang-Anteil: Härte bei 3,4 kHz dynamisch entschärfen + dezenter Obertonglanz
        ol = eq[0].process (ol, 0); orr = eq[1].process (orr, 0);
        for (int b = 0; b < kRes; ++b) if (resCut[b] < -0.05) { ol = resEq[b][0].process (ol, 0); orr = resEq[b][1].process (orr, 0); }
        const double air = 1.6 * silk;
        const double al = airHp[0].process (ol, 0), ar = airHp[1].process (orr, 0);
        ol += air * al * std::abs (al); orr += air * ar * std::abs (ar);
        // Sicherheits-Spitzenfänger (nur Überschüsse)
        const double pk = std::max (std::abs (ol), std::abs (orr));
        const double over = std::max (0.0, gainToDb (pk + 1e-12) - (-4.0));
        const double tg = -over * 0.85;
        pkEnv += (tg < pkEnv ? pkA : pkR) * (tg - pkEnv);
        const double pg = dbToGain (pkEnv);
        l = ol * pg; r = orr * pg;
    }

    int lastClass() const { return cls; }
    bool lastVoiced() const { return voicedNow; }   // echter Ton (Vokal) im letzten Analysebild   // 0 Vokal, 1 Zischlaut, 2 Atmer, 3 Anfang, 4 Stille
    double lastGain() const { return g2 + mkUp; }
    double lowCutDb() const { return lowCut; }
    double resCutDb() const { double m = 0; for (double c : resCut) m = std::min (m, c); return m; }
    double f0() const { return f0Sm; }

private:
    void frame()
    {
        // Wahrgenommene Lautheit (K-gewichtet) über das 20-ms-Fenster
        double ek = 0; for (double v : kw) ek += v * v;
        const double Ls = 10.0 * std::log10 (ek / win + 1e-12);
        const double hfR = hfAcc / (totAcc + 1e-12), hsR = hsAcc / (totAcc + 1e-12), lowR = lowAcc / (totAcc + 1e-12);
        const double totDb = 10.0 * std::log10 (totAcc / hop + 1e-12);
        hfAcc = totAcc = hsAcc = lowAcc = 0.0;
        double resDb[kRes];
        for (int b = 0; b < kRes; ++b) { resDb[b] = 10.0 * std::log10 (resAcc[b] / hop + 1e-14); resAcc[b] = 0.0; }
        const double voicing = voicingNow();

        // Laut-Klasse
        const bool silent = Ls < -58.0 || Ls < Lp - 32.0;
        const bool sib = ! silent && ((hfR > 0.38 && voicing < 0.55) || hfR > 0.6);
        const bool onset = ! silent && Ls - LsPrev[1] > 7.0;
        if (onset) onsetLeft = 2;
        const bool voiced = ! silent && ! sib && voicing >= 0.45;
        voicedNow = voiced;
        const bool breath = ! silent && ! sib && ! voiced && Ls < Lp - 10.0;
        LsPrev[1] = LsPrev[0]; LsPrev[0] = Ls;

        // Phrasen- und Gesamtlautheit nur aus gesungenen Stellen
        if (voiced) { Lp += (1.0 - std::exp (-0.005 / 1.2)) * (Ls - Lp); Lg += (1.0 - std::exp (-0.005 / 8.0)) * (Ls - Lg); }

        constexpr double Ptgt = -20.0;
        const double fr = front, em = emotion;
        // innerhalb der Phrase gleichmäßig (Silben auf Phrasenniveau), Phrasen selbst nur teilweise angleichen
        const double sSyl = (0.6 + 0.4 * fr) * (1.0 - 0.3 * em);
        const double sPhr = (0.45 + 0.5 * fr) * (1.0 - 0.6 * em);
        double target;
        double tc = 0.014;
        if (voiced || (! sib && ! breath && ! silent))
        {
            const double gw = std::min (1.0, 2.0 * amt);                       // bei 0 % keine automatische Gesamt-Anhebung
            target = ((Lp - Ls) * sSyl + (Ptgt - Lp) * sPhr * gw + (Ptgt - Lg) * (1.0 - sPhr) * 0.9 * gw);
            target = std::clamp (target, -18.0, 10.0);
            lastVoicedG = target; cls = 0;
        }
        else if (sib)    { target = std::min (lastVoicedG, 0.0) - 2.0 * silk; tc = 0.006; cls = 1; }
        else if (breath) { target = std::min (lastVoicedG, 0.0) - 3.0; tc = 0.010; cls = 2; }
        else             { target = std::min (lastVoicedG, 0.0); tc = 0.030; cls = 4; }
        if (onsetLeft > 0) { --onsetLeft; target = std::max (target, g2); cls = 3; }   // Konsonanten-Anfang nicht wegdrücken
        gt = target;
        smC = 1.0 - std::exp (-1.0 / (tc * fs));

        // --- Low-End-Dynamic-EQ (stimmabhängig): erwarteter Tiefen-Anteil hängt von der Stimmlage ab.
        // Tiefe Stimmen (Grundton < ~160 Hz) dürfen weniger "Bauch" haben -> werden eingebettet;
        // hohe, energische Stimmen behalten ihren Body (höhere Toleranz, kleiner Maximal-Cut).
        if (voiced && f0Hz > 0) f0Sm = f0Sm <= 0 ? f0Hz : f0Sm + 0.05 * (f0Hz - f0Sm);
        if (voiced)
        {
            const double hi = std::clamp ((f0Sm - 140.0) / 120.0, 0.0, 1.0);       // 0 = tiefe Männerstimme, 1 = Frauenstimme
            const double allow = 0.30 + 0.25 * hi;                                    // erlaubter Tiefen-Anteil
            const double excess = 10.0 * std::log10 (std::max (lowR, 1e-6) / allow);
            const double cap = (2.0 + 4.0 * amt) * (1.0 - 0.65 * hi);
            const double want = -std::clamp ((excess + 1.0) * (0.5 + 0.5 * amt), 0.0, cap);
            lowCut += 0.25 * (want - lowCut);
            const double fc = std::clamp (f0Sm > 0 ? 1.6 * f0Sm : 200.0, 160.0, 320.0);
            for (int c = 0; c < 2; ++c) lowEq[c].peak (fs, fc, 0.9, lowCut);
        }
        else if (silent) lowCut *= 0.9;

        // --- Resonanz-Reduktion in den Höhen: schmale Bänder, die über die Nachbarn herausstechen, werden
        // dynamisch abgesenkt – nur der Überschuss, nicht die Stimme selbst; wirkt mit mehr Stärke etwas mehr
        for (int b = 0; b < kRes; ++b)
        {
            resLvl[b] = resDb[b];
            double nb = 0; int nn = 0;
            for (int k = std::max (0, b - 2); k <= std::min (kRes - 1, b + 2); ++k) if (k != b) { nb += resDb[k]; ++nn; }
            nb /= std::max (1, nn);
            const bool loudEnough = resDb[b] > totDb - 40.0 && ! silent;
            const double over = loudEnough ? resDb[b] - nb - (6.0 - 2.0 * amt) : 0.0;     // Schwelle 6 dB -> 4 dB
            const double capR = 1.5 + 4.5 * amt;
            const double want = -std::clamp (over * (0.4 + 0.5 * amt), 0.0, capR) * (sib ? 0.6 : 1.0);
            resCut[b] += (want < resCut[b] ? 0.5 : 0.12) * (want - resCut[b]);
            for (int c = 0; c < 2; ++c) resEq[b][c].peak (fs, kResF[b], 4.0, resCut[b]);
        }

        // Härte-Zähmung: mehr Anhebung oder harter 2,5–5-kHz-Anteil -> sanft bei 3,4 kHz absenken
        const double want = -silk * (0.30 * std::max (0.0, gt) + 14.0 * std::max (0.0, hsR - 0.18));
        cutDb += 0.35 * (std::clamp (want, -6.0, 0.0) - cutDb);
        for (int c = 0; c < 2; ++c) eq[c].peak (fs, 3400.0, 1.2, cutDb);
    }

    double voicingNow()
    {
        // Autokorrelation auf 4-fach dezimiertem Fenster (80 Hz .. 1 kHz)
        const int n = std::min (512, win / dec); double x[512];
        for (int i = 0; i < n; ++i)
        {
            double s = 0; for (int j = 0; j < dec; ++j) s += ana[(size_t) ((ap + dec * i + j) % win)];
            x[i] = s / dec;
        }
        const double dfs = fs / dec;
        const int lo = std::max (2, (int) (dfs / 1000.0)), hi = std::min (n - 8, (int) (dfs / 80.0));
        double best = 0; int bestLag = 0;
        for (int lag = lo; lag <= hi; ++lag)
        {
            double s = 0, e0 = 0, e1 = 0;
            for (int i = 0; i + lag < n; ++i) { s += x[i] * x[i + lag]; e0 += x[i] * x[i]; e1 += x[i + lag] * x[i + lag]; }
            const double v = s / std::sqrt (e0 * e1 + 1e-20);
            if (v > best) { best = v; bestLag = lag; }
        }
        // Oktavfehler vermeiden: wenn die doppelte Periode fast genauso gut passt, ist das der echte Grundton
        int useLag = bestLag;
        if (bestLag > 0 && 2 * bestLag <= hi)
        {
            const int lag = 2 * bestLag; double s = 0, e0 = 0, e1 = 0;
            for (int i = 0; i + lag < n; ++i) { s += x[i] * x[i + lag]; e0 += x[i] * x[i]; e1 += x[i + lag] * x[i + lag]; }
            if (s / std::sqrt (e0 * e1 + 1e-20) > 0.93 * best) useLag = lag;
        }
        f0Hz = best > 0.45 && useLag > 0 ? dfs / useLag : 0.0;
        return best;
    }

    double fs = 48000; int hop = 240, win = 960, look = 960, dp = 0, ap = 0, cnt = 0;
    std::vector<double> dl[2], ana, kw;
    Biquad kHp, kSh, hfHp, hsBp1, hsBp2, airHp[2], eq[2];
    double Lp = -24, Lg = -24, lastVoicedG = 0, gt = 0, g1 = 0, g2 = 0, smC = 0.001, LsPrev[2] { -80, -80 }, cutDb = 0, pkEnv = 0, pkA = 0, pkR = 0;
    double hfAcc = 0, totAcc = 0, hsAcc = 0, lowAcc = 0, lowCut = 0, f0Hz = 0, f0Sm = 0, amt = 0.5, mkUp = 0;
    int dec = 4;
    Biquad lowBp1, lowBp2, lowEq[2];
    static constexpr int kRes = 9;
    static constexpr double kResF[kRes] = { 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000 };
    Biquad resDet[kRes], resEq[kRes][2];
    double resAcc[kRes] {}, resLvl[kRes] {}, resCut[kRes] {};
    int onsetLeft = 0, cls = 4; bool voicedNow = false;
};
} // namespace km
