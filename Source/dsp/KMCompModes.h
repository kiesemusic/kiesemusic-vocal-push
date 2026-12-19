// KieseMusic Vocal Push – alternative Kompressor-Charaktere (Prototyp zum Vorhören)
//   OPTO    – optischer Charakter: weiches RMS-Ansprechen, programmabhängiges 2-Stufen-Release, sanft & glatt
//   FET     – schnell & bissig: Peak-Detektor, sehr schnelle Attack, Feedback, ungerade Obertöne, nach vorne
//   VARIMU  – Röhre: Ratio wächst mit dem Pegel, langsame Attack, gerade Obertöne, warm & breit
//   VCA     – sauber & punchy: RMS feed-forward, mittlere Attack lässt Konsonanten durch, kontrolliert
//   NY      – Parallel-Kompression: stark zerdrückte Kopie wird unter das Original gemischt, Luft-Anhebung
//   MBAND   – Vocal-Multiband: Body / Präsenz / Luft getrennt geregelt, sehr gleichmäßige Klangfarbe
#pragma once
#include "KMDsp.h"
#include <cmath>
#include <algorithm>
#include <array>

namespace km::comp
{

// Make-up-Zuschlag (dB bei Stärke 100 %), so kalibriert, dass alle Typen etwa gleich laut wie PUSH sind
inline double mkOpto  (double a) { return 2.2 + 6.8 * (1.0 - std::exp (-a / 0.18)); }
inline double mkMulti (double a) { return 2.6 + 5.3 * (1.0 - std::exp (-a / 0.18)) + 1.8 * std::pow (a, 0.7); }

inline double softKneeGain (double xDb, double T, double R, double W)
{
    const double d = xDb - T;
    if (2.0 * d < -W) return 0.0;
    if (2.0 * std::abs (d) <= W) return (1.0 / R - 1.0) * (d + W / 2.0) * (d + W / 2.0) / (2.0 * W);
    return (1.0 / R - 1.0) * d;
}

// amt 0..1 steuert bei allen Typen die Stärke (wie PUSH)
class Opto
{
public:
    void prepare (double f) { fs = f; rmsC = timeCoef (12.0, fs); attC = timeCoef (10.0, fs); fastRel = timeCoef (60.0, fs);
                              slowMin = 500.0; memC = timeCoef (1500.0, fs); avgC = timeCoef (1500.0, fs); hp.highPass (fs, 90.0); env = 0; pw = 1e-9; mem = 0; grAvg = 0; gainNow = 0;
                              refUp = timeCoef (50.0, fs); refDn = timeCoef (3000.0, fs); ref = -60.0; }
    // LÜCKEN-HALTEN (v20.3): liegt das Signal deutlich unter dem Gesangspegel (Pause, Atmer, Wortanfang),
    // erholt sich die Verstärkung nicht -> T/D/P und Atmer bleiben im natürlichen Verhältnis zum Vokal
    bool gapHold = false;
    inline void process (double& l, double& r, double amt)
    {
        const double s = 0.5 * (hp.process (l, 0) + hp.process (r, 1));
        pw += rmsC * (s * s - pw);
        const double xDb = gainToDb (std::sqrt (pw) * 1.41);
        const double tgt = softKneeGain (xDb, -24.0 - 22.0 * amt, 4.0 + 3.0 * amt, 14.0);
        ref += (xDb > ref ? refUp : refDn) * (xDb - ref);
        const double hold = gapHold ? std::clamp ((ref - 10.0 - xDb) / 6.0, 0.0, 1.0) : 0.0;
        // "Zelle lädt sich auf": je länger komprimiert wurde, desto langsamer das Release
        mem += memC * ((tgt < -1.0 ? 1.0 : 0.0) - mem);
        const double slowC = timeCoef (slowMin + 2500.0 * mem, fs);
        if (tgt < env) env += attC * (tgt - env);
        else env += (1.0 - hold) * (env < tgt - 3.0 ? fastRel : slowC) * (tgt - env);   // erste 3 dB schnell, Rest langsam
        if (pw > 3.0e-5) grAvg += avgC * (-env - grAvg);           // mittlere Reduktion beim Singen -> Make-up
        gainNow = env + grAvg + mkOpto (amt);
        const double g = dbToGain (gainNow);
        l *= g; r *= g;
    }
    double gainDb() const { return gainNow; }
    double reductionDb() const { return -env; }
private:
    double fs = 48000, rmsC = 0, attC = 0, fastRel = 0, slowMin = 500, memC = 0, env = 0, pw = 1e-9, mem = 0, avgC = 0, grAvg = 0, gainNow = 0;
    double refUp = 0, refDn = 0, ref = -60.0;
    Biquad hp;
};

class Fet
{
public:
    void prepare (double f) { fs = f; attC = timeCoef (0.15, fs); relC = timeCoef (55.0, fs); env = 0; fb = 0; }
    inline void process (double& l, double& r, double amt)
    {
        // Feedback: Detektor sieht das bereits komprimierte Signal
        const double pk = std::max (std::abs (l), std::abs (r)) * dbToGain (fb);
        const double R = 4.0 + 8.0 * amt;
        const double tgt = softKneeGain (gainToDb (pk), -20.0 - 22.0 * amt, R, 3.0) * 1.6;
        env += (tgt < env ? attC : relC) * (tgt - env);
        fb = env;
        const double g = dbToGain (env + 4.0 + 12.0 * amt);
        l = sat (l * g, amt); r = sat (r * g, amt);
    }
private:
    static double sat (double x, double a) { const double d = 1.0 + 1.5 * a; return std::tanh (x * d) / d * (1.0 + 0.15 * a); }   // ungerade Obertöne
    double fs = 48000, attC = 0, relC = 0, env = 0, fb = 0;
};

class VariMu
{
public:
    void prepare (double f) { fs = f; rmsC = timeCoef (5.0, fs); attC = timeCoef (12.0, fs); relC = timeCoef (350.0, fs);
                              env = 0; pw = 1e-9; fb = 0; warm.lowShelf (fs, 180.0, 1.5); dcL = dcR = 0; dcC = timeCoef (20.0, fs); }
    inline void process (double& l, double& r, double amt)
    {
        const double m = 0.5 * (l * l + r * r) * dbToGain (2.0 * fb);
        pw += rmsC * (m - pw);
        const double x = gainToDb (std::sqrt (pw) * 1.41);
        const double T = -22.0 - 22.0 * amt;
        // Ratio steigt mit dem Pegel (Remote-Cutoff-Röhre): sehr breites Knie
        const double over = std::max (0.0, x - T + 12.0);
        const double tgt = -0.05 * (1.0 + amt) * over * over / (1.0 + 0.04 * over);
        env += (tgt < env ? attC : relC) * (tgt - env);
        fb = env;
        const double g = dbToGain (env + 3.0 + 9.0 * amt);
        l = tube (warm.process (l * g, 0), dcL, amt); r = tube (warm.process (r * g, 1), dcR, amt);
    }
private:
    double tube (double x, double& dc, double a)
    {
        const double k = 0.25 + 0.5 * a;
        double y = x + k * x * x * 0.6;                           // gerade Obertöne
        y = std::tanh (y * 1.1) / 1.1;
        dc += dcC * (y - dc); return y - dc;
    }
    double fs = 48000, rmsC = 0, attC = 0, relC = 0, env = 0, pw = 1e-9, fb = 0, dcL = 0, dcR = 0, dcC = 0;
    Biquad warm;
};

class Vca
{
public:
    void prepare (double f) { fs = f; rmsC = timeCoef (4.0, fs); attC = timeCoef (3.0, fs); relFast = timeCoef (80.0, fs); relSlow = timeCoef (600.0, fs);
                              e1 = e2 = 0; pw = 1e-9; hp.highPass (fs, 100.0); }
    inline void process (double& l, double& r, double amt)
    {
        const double s = 0.5 * (hp.process (l, 0) + hp.process (r, 1));
        pw += rmsC * (s * s - pw);
        const double tgt = softKneeGain (gainToDb (std::sqrt (pw) * 1.41), -24.0 - 22.0 * amt, 4.0 + 4.0 * amt, 6.0);
        // Auto-Release (zwei parallele Hüllkurven, die tiefere gewinnt)
        e1 += (tgt < e1 ? attC : relFast) * (tgt - e1);
        e2 += (tgt < e2 ? attC * 0.3 : relSlow) * (tgt - e2);
        const double env = std::min (e1, e2 * 0.6 + e1 * 0.4);
        const double g = dbToGain (env + 3.0 + 10.0 * amt);
        l *= g; r *= g;
    }
private:
    double fs = 48000, rmsC = 0, attC = 0, relFast = 0, relSlow = 0, e1 = 0, e2 = 0, pw = 1e-9;
    Biquad hp;
};

class NewYork
{
public:
    void prepare (double f) { fs = f; fet.prepare (fs); air.highShelf (fs, 7000.0, 5.0); mid.peak (fs, 2500.0, 0.8, 2.0); body.lowShelf (fs, 200.0, 2.0); }
    inline void process (double& l, double& r, double amt)
    {
        double cl = l, cr = r;
        fet.process (cl, cr, 1.0);                                   // komplett zerdrückt
        cl = air.process (mid.process (body.process (cl, 0), 0), 0);
        cr = air.process (mid.process (body.process (cr, 1), 1), 1);
        const double mix = 0.5 + 0.7 * amt;
        const double dry = 1.0;
        l = l * dry + cl * mix * 0.6; r = r * dry + cr * mix * 0.6;
    }
private:
    double fs = 48000; Fet fet; Biquad air, mid, body;
};

class MultiBand
{
public:
    void prepare (double f)
    {
        fs = f;
        for (int c = 0; c < 2; ++c) { lp1[c].lowPass (fs, 350.0); lp1b[c].lowPass (fs, 350.0); hp1[c].highPass (fs, 350.0); hp1b[c].highPass (fs, 350.0);
                                      lp2[c].lowPass (fs, 5000.0); lp2b[c].lowPass (fs, 5000.0); hp2[c].highPass (fs, 5000.0); hp2b[c].highPass (fs, 5000.0); }
        for (int b = 0; b < 3; ++b) { pw[b] = 1e-9; env[b] = 0; }
        rmsC = timeCoef (8.0, fs); attC = timeCoef (4.0, fs); relC = timeCoef (120.0, fs); avgC = timeCoef (1500.0, fs);
        grAvg = {}; inPw = 1e-9; gainNow = 0; redNow = {};
    }
    double gainDb() const { return gainNow; }
    double reductionDb() const { return std::max ({ redNow[0], redNow[1], redNow[2] }); }
    inline void process (double& l, double& r, double amt)
    {
        double in[2] = { l, r }, band[3][2];
        for (int c = 0; c < 2; ++c)
        {
            const double lo = lp1b[c].process (lp1[c].process (in[c], 0), 0);
            const double rest = hp1b[c].process (hp1[c].process (in[c], 0), 0);
            band[0][c] = lo;
            band[1][c] = lp2b[c].process (lp2[c].process (rest, 0), 0);
            band[2][c] = hp2b[c].process (hp2[c].process (rest, 0), 0);
        }
        inPw += rmsC * (0.5 * (l * l + r * r) - inPw);
        const bool singing = inPw > 3.0e-5;
        static constexpr double offs[3] = { -4.0, 0.0, -14.0 }, mkB[3] = { 1.0, 2.0, 4.0 };
        for (int b = 0; b < 3; ++b)
        {
            const double m = 0.5 * (band[b][0] * band[b][0] + band[b][1] * band[b][1]);
            pw[b] += rmsC * (m - pw[b]);
            const double tgt = softKneeGain (gainToDb (std::sqrt (pw[b]) * 1.41), offs[b] - 25.0 - 20.0 * amt, 4.0 + 4.0 * amt, 8.0);
            env[b] += (tgt < env[b] ? attC : relC) * (tgt - env[b]);
            if (singing) grAvg[b] += avgC * (-env[b] - grAvg[b]);
            const double gd = env[b] + grAvg[b] + mkMulti (amt) + (mkB[b] - 2.0) * amt;
            if (b == 1) gainNow = gd;
            redNow[b] = -env[b];
            const double g = dbToGain (gd);
            band[b][0] *= g; band[b][1] *= g;
        }
        l = band[0][0] + band[1][0] + band[2][0];
        r = band[0][1] + band[1][1] + band[2][1];
    }
private:
    double fs = 48000, rmsC = 0, attC = 0, relC = 0, avgC = 0, inPw = 1e-9, gainNow = 0;
    std::array<double, 3> pw {}, env {}, grAvg {}, redNow {};
    Biquad lp1[2], lp1b[2], hp1[2], hp1b[2], lp2[2], lp2b[2], hp2[2], hp2b[2];
};

} // namespace km::comp
