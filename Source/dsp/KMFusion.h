// KieseMusic Vocal Push – FUSION: ein Kompressor aus vielen Kompressoren
// Jeder Typ arbeitet dort, wo er am besten ist – die Anteile verschieben sich mit dem PUSH-Regler,
// aber schon ab wenigen Prozent greift die ganze Mischung spürbar:
//   SPECTRAL      hält die Klangbalance (Body / Präsenz / Luft) nah an der eigenen Durchschnitts-Klangfarbe
//   PHONEME       Vokale, Zischlaute, Atmer/H-Laute und Silbenanfänge werden unterschiedlich behandelt ┐
//                 (auch in allen folgenden Stufen: zwischen den Vokalen wird nichts "hochgezogen")
//   PHRASE        Phrasen werden erkannt und als Ganzes angeglichen, die Dynamik innerhalb bleibt  ├ (Velvet-Kern)
//   ADAPTIVE RMS  Regelung nach wahrgenommener Lautheit, Schwellen folgen dem Gesang              ┘
//   OPTO          weicher, programmabhängiger "Kleber" (langsames Release, wenn lange komprimiert wurde)
//   VCA           kontrollierter Punch: mittlere Attack lässt Konsonanten durch, Auto-Release
//   DIODE BRIDGE  dicht und farbig: weiches, breites Knie, dazu Obertöne je nach Reduktion
//   FET           schnell und bissig: fängt Spitzen, bringt die Stimme nach vorne (ungerade Obertöne)
//   DOWNWARD      sauberer Spitzen-Begrenzer am Ende
//   MIX-AWARE     mit Sidechain (Beat/Instrumental): dichte Songstellen -> dichter, ruhige Stellen -> mehr Gefühl
#pragma once
#include "KMDsp.h"
#include "KMVelvet.h"
#include <cmath>
#include <algorithm>
#include <array>

namespace km
{
class Fusion
{
public:
    void prepare (double f)
    {
        fs = f;
        velvet.prepare (fs);
        hop = std::max (1, (int) std::lround (0.005 * fs)); cnt = 0;
        // Spectral: Detektor-Bänder + dynamische EQs
        static const double fc[3] = { 180.0, 3000.0, 10000.0 };
        for (int b = 0; b < 3; ++b)
        {
            if (b == 0) { det[b][0].lowPass (fs, 250.0); det[b][1].lowPass (fs, 250.0); }
            else if (b == 1) { det[b][0].highPass (fs, 2000.0); det[b][1].lowPass (fs, 5000.0); }
            else { det[b][0].highPass (fs, 8000.0); det[b][1].highPass (fs, 8000.0); }
            acc[b] = 0; dev[b] = 0; avgRel[b] = -20; spCut[b] = 0; spSm[b] = 0;
            for (int c = 0; c < 2; ++c) { if (b == 0) eq[b][c].lowShelf (fs, fc[b], 0.0); else if (b == 2) eq[b][c].highShelf (fs, fc[b], 0.0); else eq[b][c].peak (fs, fc[b], 0.9, 0.0); }
        }
        totAcc = 0; spAvgC = 1.0 - std::exp (-0.005 / 2.5);
        hp.highPass (fs, 90.0); hp2.highPass (fs, 90.0);
        // Stufen-Zeiten
        oRms = timeCoef (12.0, fs); oAtt = timeCoef (10.0, fs); oRelF = timeCoef (60.0, fs); oMemC = timeCoef (1500.0, fs);
        vRms = timeCoef (4.0, fs); vAtt = timeCoef (3.0, fs); vRelF = timeCoef (80.0, fs); vRelS = timeCoef (600.0, fs);
        dRms = timeCoef (8.0, fs); dAtt = timeCoef (6.0, fs); dRel = timeCoef (180.0, fs);
        fAtt = timeCoef (0.2, fs); fRel = timeCoef (50.0, fs);
        cAtt = timeCoef (0.3, fs); cRel = timeCoef (40.0, fs);
        exAtt = timeCoef (4.0, fs); exRel = timeCoef (25.0, fs);
        avgC = timeCoef (2500.0, fs); mkC = timeCoef (30000.0, fs);   // Make-up passt sich nur sehr langsam an (sonst würde es die Regelung wieder aufheben)
        mixFast = timeCoef (400.0, fs); mixSlow = timeCoef (8000.0, fs);
        reset();
    }
    void reset()
    {
        oPw = vPw = dPw = 1e-9; oEnv = vE1 = vE2 = dEnv = fEnv = fFb = cEnv = 0; oMem = 0;
        lvlAvg = -22.0; grAvg = 7.0; grNow = 0; dcL = dcR = 0;
        mixF = mixS = -60.0; density = 0.5;
        grHold = 0; extraSm = 0; clsFifo.fill (4); clsPos = 0;
    }
    int latencySamples() const { return velvet.latencySamples(); }

    // PUSH-Regler 0..1
    void setAmount (double a) { amt = std::clamp (a, 0.0, 1.0); }
    // Mix-Aware: Pegel des Sidechain-Signals (Beat/Instrumental) in dB pro Block; ohne Sidechain -> neutral
    void setMixLevel (double db, bool present, int blockLen)
    {
        if (! present) { density += 0.02 * (0.5 - density); return; }
        const double k = std::min (1.0, blockLen / std::max (1.0, 0.4 * fs)), ks = std::min (1.0, blockLen / std::max (1.0, 8.0 * fs));
        mixF += k * (db - mixF); mixS += ks * (db - mixS);
        const double rel = mixF - mixS;                                 // dichte Stelle > 0, ruhige Stelle < 0
        density += 0.05 * (std::clamp (0.5 + rel / 12.0, 0.0, 1.0) - density);
    }

    inline void process (double& l, double& r)
    {
        const double a = amt;
        // Anteile der Typen (alle immer dabei, Gewichte wandern mit PUSH)
        const double wSpec = 0.55 + 0.35 * a;
        const double wOpto = 0.95 - 0.2 * a;                               // unten: weicher Kleber
        const double wVca  = 0.45 + 0.55 * std::sin (3.14159265 * std::min (1.0, a * 1.15));   // Mitte: Punch
        const double wDio  = 0.35 + 0.55 * a;                               // oben: dichter und farbiger
        const double wFet  = (0.25 + 0.85 * a) * (0.8 + 0.4 * density);     // oben: nach vorne
        const double em    = std::clamp (0.5 - 0.42 * a - 0.25 * (density - 0.5), 0.05, 0.6);

        // --- SPECTRAL: dynamische Klangbalance (vor der Regelung)
        {
            const double m = 0.5 * (l + r);
            for (int b = 0; b < 3; ++b) { const double v = det[b][1].process (det[b][0].process (m, 0), 0); acc[b] += v * v; }
            totAcc += m * m;
            if (++cnt >= hop) { cnt = 0; spectralFrame (wSpec); clsFifo[(size_t) (clsPos = (clsPos + 1) % 8)] = -1; }
            for (int b = 0; b < 3; ++b)
            {
                spSm[b] += 0.002 * (spCut[b] - spSm[b]);
                if (std::abs (spSm[b]) > 0.05) { l = eq[b][0].process (l, 0); r = eq[b][1].process (r, 0); }
            }
        }
        // --- PHONEME + PHRASE + ADAPTIVE RMS (Velvet-Kern mit 20 ms Vorausschau)
        velvet.setAmount (0.32 + 0.6 * a);
        velvet.emotion = (float) em;
        velvet.process (l, r);
        // Laut-Klasse zum Zeitpunkt der Ausgabe (Velvet analysiert 20 ms = 4 Bilder voraus)
        if (clsFifo[(size_t) clsPos] < 0) clsFifo[(size_t) clsPos] = velvet.lastClass() + (velvet.lastVoiced() ? 0 : 10);   // +10 = ohne Ton
        const int clsRaw = std::max (0, clsFifo[(size_t) ((clsPos + 8 - 4) % 8)]);
        const int clsOut = clsRaw % 10; const bool toneless = clsRaw >= 10;
        // Vokal = echter Ton; ein Silbenanfang ohne Ton (H, S, T …) zählt NICHT als Vokal -> wird geglättet statt hochgezogen
        const bool vowelLike = ! toneless && (clsOut == 0 || clsOut == 3); dbgCls = clsOut;

        // Pegel nach dem Kern (Schwellen der folgenden Stufen hängen daran -> adaptiv)
        const double sm = 0.5 * (hp.process (l, 0) + hp2.process (r, 0));
        oPw += oRms * (sm * sm - oPw); vPw += vRms * (sm * sm - vPw); dPw += dRms * (sm * sm - dPw);
        const double lv = gainToDb (std::sqrt (oPw) * 1.41);
        const bool singing = oPw > 2.0e-5;
        if (singing) lvlAvg += avgC * (lv - lvlAvg);

        // --- OPTO: weich, programmabhängig
        {
            const double tgt = knee (lv, lvlAvg - 3.0 - 4.0 * a, 3.0 + 1.5 * a, 10.0);
            oMem += oMemC * ((tgt < -1.0 ? 1.0 : 0.0) - oMem);
            const double slowC = timeCoef (450.0 + 2500.0 * oMem, fs);
            if (tgt < oEnv) oEnv += oAtt * (tgt - oEnv);
            else oEnv += (oEnv < tgt - 3.0 ? oRelF : slowC) * (tgt - oEnv);
        }
        // --- VCA: Punch, Konsonanten dürfen durch
        {
            const double x = gainToDb (std::sqrt (vPw) * 1.41);
            const double tgt = knee (x, lvlAvg + 1.0 - 4.0 * a, 4.0 + 3.0 * a, 6.0);
            vE1 += (tgt < vE1 ? vAtt : vRelF) * (tgt - vE1);
            vE2 += (tgt < vE2 ? vAtt * 0.3 : vRelS) * (tgt - vE2);
        }
        const double vEnv = std::min (vE1, vE2 * 0.6 + vE1 * 0.4);
        // --- DIODE BRIDGE: breites Knie, dicht
        {
            const double x = gainToDb (std::sqrt (dPw) * 1.41);
            const double tgt = knee (x, lvlAvg - 6.0 - 3.0 * a, 2.2 + 1.5 * a, 18.0);
            dEnv += (tgt < dEnv ? dAtt : dRel) * (tgt - dEnv);
        }
        double grDb = wOpto * oEnv + wVca * vEnv + wDio * dEnv;

        // --- FET: schnelle Spitzen mit Feedback (Detektor sieht das schon geregelte Signal)
        {
            const double pk = std::max (std::abs (l), std::abs (r)) * dbToGain (grDb + fFb);
            const double tgt = knee (gainToDb (pk + 1e-12), lvlAvg + 5.0 - 4.0 * a, 8.0 + 6.0 * a, 3.0);
            fEnv += (tgt < fEnv ? fAtt : fRel) * (tgt - fEnv);
            fFb = fEnv * wFet;
        }
        grDb += wFet * fEnv;
        // PHONEME in allen Stufen: Zischlaute, Atmer und H-Laute bekommen nie mehr Pegel als der Vokal davor
        // (die Regelung "lässt nicht los"), dazu eine sanfte eigene Absenkung
        if (vowelLike) grHold += 0.02 * (grDb - grHold);
        else grDb = std::min (grDb, grHold);
        const double extra = vowelLike ? 0.0 : clsOut == 1 ? -(1.5 + 2.5 * a) : clsOut == 2 ? -(6.0 + 6.0 * a) : clsOut == 3 ? -(7.0 + 5.0 * a) : -(3.0 + 4.0 * a);
        extraSm += (extra < extraSm ? exAtt : exRel) * (extra - extraSm);
        grDb += extraSm;
        grNow = grDb;
        // Make-up: fest je PUSH-Stellung (die Schwellen folgen dem Gesang, daher ist die mittlere Reduktion pegelunabhängig)
        const double g = dbToGain (grDb + mkUp());
        l *= g; r *= g;

        // Färbung: Diode-Bridge (gerade Obertöne je nach Reduktion) + FET (ungerade, dezent)
        {
            const double dk = std::clamp (-dEnv * wDio / 12.0, 0.0, 1.0) * (0.10 + 0.25 * a);
            const double fk = (0.25 + 0.6 * a) * std::clamp (-fEnv * wFet / 8.0, 0.0, 1.0);
            l = colour (l, dk, fk, dcL); r = colour (r, dk, fk, dcR);
        }
        // --- DOWNWARD: sauberer Spitzenfänger am Ende
        {
            const double pk = std::max (std::abs (l), std::abs (r));
            const double over = std::max (0.0, gainToDb (pk + 1e-12) - (-3.0));
            const double tg = -over * 0.9;
            cEnv += (tg < cEnv ? cAtt : cRel) * (tg - cEnv);
            const double cg = dbToGain (cEnv);
            l *= cg; r *= cg;
        }
    }

    // Anzeige: Gesamt-Regelung in dB (negativ = leiser, positiv = lauter)
    int dbgCls = 0;   // Laut-Klasse am Ausgang (für Tests)
    double lastGain() const { return velvet.lastGain() + grNow + mkUp(); }
    double reductionDb() const { return std::max (0.0, -(velvet.lastGain() + grNow)); }

private:
    static double knee (double xDb, double T, double R, double W)
    {
        const double d = xDb - T;
        if (2.0 * d < -W) return 0.0;
        if (2.0 * std::abs (d) <= W) return (1.0 / R - 1.0) * (d + W / 2.0) * (d + W / 2.0) / (2.0 * W);
        return (1.0 / R - 1.0) * d;
    }
    double colour (double x, double dk, double fk, double& dc) const
    {
        double y = x + dk * x * x;                                         // gerade Obertöne (Diode)
        if (fk > 1e-4) { const double d = 1.0 + 1.2 * fk; y = std::tanh (y * d) / d * (1.0 + 0.1 * fk); }   // ungerade (FET)
        dc += 0.0005 * (y - dc);
        return y - dc;
    }
    double mkUp() const
    {
        static const double tb[5] = { 4.5, 11.6, 15.9, 17.4, 18.9 };     // gleich laut wie VELVET (gemessen)
        const double x = amt * 4.0; const int i0 = std::min (3, (int) x);
        return tb[i0] + (tb[i0 + 1] - tb[i0]) * (x - i0);
    }
    void spectralFrame (double w)
    {
        const double tot = totAcc / hop; totAcc = 0;
        const double totDb = 10.0 * std::log10 (tot + 1e-14);
        const bool active = totDb > -55.0;
        static const double maxCut[3] = { 5.0, 4.0, 4.0 }, maxBoost[3] = { 2.5, 2.5, 3.0 };
        for (int b = 0; b < 3; ++b)
        {
            const double rel = 10.0 * std::log10 (acc[b] / hop + 1e-14) - totDb; acc[b] = 0;
            if (! active) { spCut[b] *= 0.97; continue; }
            avgRel[b] += spAvgC * (rel - avgRel[b]);
            const double d = rel - avgRel[b];                               // Abweichung von der eigenen Durchschnitts-Klangfarbe
            const double ratio = 0.25 + 0.4 * w;
            spCut[b] = std::clamp (-d * ratio, -maxCut[b], maxBoost[b] * 0.5);
            for (int c = 0; c < 2; ++c)
            {
                if (b == 0) eq[b][c].lowShelf (fs, 180.0, spCut[b]);
                else if (b == 2) eq[b][c].highShelf (fs, 10000.0, spCut[b]);
                else eq[b][c].peak (fs, 3000.0, 0.9, spCut[b]);
            }
        }
    }

    double fs = 48000, amt = 0.5;
    Velvet velvet;
    int hop = 240, cnt = 0;
    Biquad det[3][2], eq[3][2], hp, hp2;
    double acc[3] {}, dev[3] {}, avgRel[3] {}, spCut[3] {}, spSm[3] {}, totAcc = 0, spAvgC = 0.002;
    double oRms = 0, oAtt = 0, oRelF = 0, oMemC = 0, vRms = 0, vAtt = 0, vRelF = 0, vRelS = 0, dRms = 0, dAtt = 0, dRel = 0, fAtt = 0, fRel = 0, cAtt = 0, cRel = 0;
    double avgC = 0, mkC = 0, mixFast = 0, mixSlow = 0;
    double oPw = 1e-9, vPw = 1e-9, dPw = 1e-9, oEnv = 0, vE1 = 0, vE2 = 0, dEnv = 0, fEnv = 0, fFb = 0, cEnv = 0, oMem = 0;
    double grHold = 0, extraSm = 0, exAtt = 0, exRel = 0; std::array<int, 8> clsFifo {}; int clsPos = 0;
    double lvlAvg = -22, grAvg = 0, grNow = 0, dcL = 0, dcR = 0, mixF = -60, mixS = -60, density = 0.5;
};
} // namespace km
