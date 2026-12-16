// KieseMusic Vocal Push – Dynamik: Input-Rider, De-Esser, De-Harsh, Up/Down-Kompressor, Limiter
#pragma once
#include "KMDsp.h"

namespace km
{

//==============================================================================
// Input-Rider: zwei Fader auf Silbenebene, mit 15 ms Lookahead (greift, bevor die Silbe da ist)
//   LIFT QUIET – leise Silben lauter machen
//   TAME LOUD  – laute Silben leiser machen
class InputRider
{
public:
    static constexpr double kLookMs = 15.0;
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        look = (int) std::round (kLookMs * 0.001 * fs);
        for (auto& d : delay) d.prepare (look + 8);
        minFilter.prepare (look);
        fastC = timeCoef (8.0, fs);
        slowC = timeCoef (2000.0, fs);
        attC  = timeCoef (kLookMs / 4.0, fs);
        relC  = timeCoef (55.0, fs);
        ready = true;
        reset();
    }
    void reset() { pwFast = pwSlow = 1.0e-6; gDb = 0.0; for (auto& d : delay) d.reset(); minFilter.reset(); }
    int latencySamples() const { return look; }

    // Stereo in place: Detektion auf dem aktuellen Sample, Gain auf das um 15 ms verzögerte Audio
    inline void process (double& l, double& r, int numCh, double lift, double tame)
    {
        if (! ready) return;   // nicht vorbereitet (prepare() fehlt noch): Signal unverändert durchreichen
        if (! delay[0].ok() || ! delay[1].ok()) heal();   // Speicher beschädigt: neu anlegen statt abzustürzen
        const double m = numCh > 1 ? 0.5 * (l + r) : l;
        pwFast += fastC * (m * m - pwFast);
        const double lvl = gainToDb (std::sqrt (pwFast));
        double target = 0.0;
        if (lvl > -55.0)
        {
            pwSlow += slowC * (m * m - pwSlow);
            const double ref = gainToDb (std::sqrt (pwSlow));
            const double d = lvl - ref;
            if (d < 0.0) target = std::min (-d * 1.6 * lift, 20.0 * lift);
            else         target = -std::min (d * 1.6 * tame, 20.0 * tame);
        }
        // Minimum über das Lookahead-Fenster: Absenkungen greifen rechtzeitig, Anhebungen stoppen vor lauten Silben
        const double held = minFilter.process (target);
        gDb += (held < gDb ? attC : relC) * (held - gDb);
        const double g = dbToGain (gDb);
        delay[0].push (l); l = delay[0].readInt (look) * g;
        if (numCh > 1) { delay[1].push (r); r = delay[1].readInt (look) * g; }
    }
    double currentDb() const { return gDb; }
    // Diagnose: wurde der Speicher dieses Bausteins beschädigt? (wird einmal protokolliert)
    std::atomic<bool> damaged { false }; std::string damageInfo;

private:
    void heal()
    {
        if (! damaged.load()) damageInfo = "fs " + std::to_string (fs) + " look " + std::to_string (look) + " | L " + delay[0].diag() + " | R " + delay[1].diag();
        // alte (evtl. kaputte) Puffer nicht freigeben, nur ersetzen – das Freigeben könnte selbst abstürzen
        for (auto& d : delay) new (&d) DelayLine();
        new (&minFilter) SlidingMin();
        prepare (fs);
        damaged = true;
    }
    double fs = 48000, fastC = 0, slowC = 0, attC = 0, relC = 0, pwFast = 1.0e-6, pwSlow = 1.0e-6, gDb = 0;
    int look = 0;
    bool ready = false;
    std::array<DelayLine, 2> delay;
    SlidingMin minFilter;
};

//==============================================================================
// De-Esser: dynamisches High-Shelf ab ~4,5 kHz (phasenrichtig, keine Kammfiltereffekte)
class DeEsser
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        scHP.highPass (fs, 5500.0, 0.7071);
        attC = timeCoef (0.4, fs);
        relC = timeCoef (60.0, fs);
        reset();
    }
    void reset() { scHP.reset(); shelf.reset(); env = 0.0; grDb = 0.0; applied = 0.0; counter = 0; shelf.highShelf (fs, 4500.0, 0.0); }

    inline void process (double& l, double& r, int numCh, double amount)
    {
        const double m = (numCh > 1) ? 0.5 * (l + r) : l;
        const double s = std::abs (scHP.process (m, 0));
        env += (s > env ? attC : relC) * (s - env);

        double target = 0.0;
        if (amount > 0.001)
        {
            const double T = -14.0 - 26.0 * amount;          // Schwelle -14 .. -40 dB
            const double R = 3.0 + 7.0 * amount;
            const double over = gainToDb (env) - T;
            if (over > 0.0) target = -std::min (over * (1.0 - 1.0 / R), 18.0 * amount + 2.0);
        }
        grDb += (target < grDb ? 0.3 : 0.004) * (target - grDb);

        if (++counter >= 8)
        {
            counter = 0;
            if (std::abs (grDb - applied) > 0.05) { shelf.highShelf (fs, 4500.0, grDb); applied = grDb; }
        }
        if (applied < -0.01)
        {
            l = shelf.process (l, 0);
            if (numCh > 1) r = shelf.process (r, 1);
        }
    }
    double reductionDb() const { return -grDb; }

private:
    double fs = 48000, attC = 0, relC = 0, env = 0, grDb = 0, applied = 0;
    int counter = 0;
    Biquad scHP, shelf;
};

//==============================================================================
// De-Harsh: dynamischer Resonanz-Unterdrücker
// 40 schmalbandige Detektoren (1 – 15 kHz). Jedes Band wird mit seiner spektralen
// Nachbarschaft verglichen; nur Resonanzen, die herausstechen, werden mit einem
// schmalen dynamischen Notch abgesenkt (bis -18 dB). Breitbandige Höhen bleiben unangetastet.
class DeHarsh
{
public:
    static constexpr int kBands = 40;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        const double fLo = 1000.0, fHi = std::min (15000.0, 0.42 * fs);
        for (int b = 0; b < kBands; ++b)
        {
            freq[(size_t) b] = fLo * std::pow (fHi / fLo, b / double (kBands - 1));
            det[(size_t) b].bandPass (fs, freq[(size_t) b], 9.0);
            eq[(size_t) b].peak (fs, freq[(size_t) b], 7.0, 0.0);
        }
        attC = timeCoef (1.0, fs);
        relC = timeCoef (45.0, fs);
        reset();
    }

    void reset()
    {
        for (auto& d : det) d.reset();
        for (auto& e : eq) e.reset();
        env.fill (0.0); cutDb.fill (0.0); applied.fill (0.0);
        counter = 0; active = false;
    }

    // Frequenzbereich (Bypass-Schieber links/rechts in der Grafik)
    void setRange (double loHz, double hiHz) { rangeLo = std::min (loHz, hiHz); rangeHi = std::max (loHz, hiHz); }
    static double bandFreq (int b, double fs) { const double fHi = std::min (15000.0, 0.42 * fs); return 1000.0 * std::pow (fHi / 1000.0, b / double (kBands - 1)); }

    inline void process (double& l, double& r, int numCh, double amount)
    {
        if (amount <= 0.001 && ! active) return;            // aus: kein CPU-Verbrauch
        const double m = (numCh > 1) ? 0.5 * (l + r) : l;
        for (int b = 0; b < kBands; ++b)
        {
            const double s = std::abs (det[(size_t) b].process (m, 0));
            auto& e = env[(size_t) b];
            e += (s > e ? attC : relC) * (s - e);
        }
        if (++counter >= kUpdate) { counter = 0; updateCuts (amount); }

        if (active)
            for (int b = 0; b < kBands; ++b)
            {
                if (applied[(size_t) b] <= 0.0) continue;
                l = eq[(size_t) b].process (l, 0);
                if (numCh > 1) r = eq[(size_t) b].process (r, 1);
            }
    }

    const std::array<double, kBands>& cuts() const { return cutDb; }

private:
    static constexpr int kUpdate = 32;

    void updateCuts (double amount)
    {
        std::array<double, kBands> db {};
        for (int b = 0; b < kBands; ++b) db[(size_t) b] = gainToDb (env[(size_t) b]);

        bool any = false;
        const double a = std::pow (amount, 0.8);
        for (int b = 0; b < kBands; ++b)
        {
            double target = 0.0;
            // Bandindex-basiert, damit es exakt zu den Schiebern in der Grafik passt
            const double span = std::log (freq[kBands - 1] / freq[0]) / (kBands - 1);
            const double bLo = std::log (rangeLo / freq[0]) / span, bHi = std::log (rangeHi / freq[0]) / span;
            const double inRange = std::clamp (std::min (b - bLo, bHi - b) + 1.0, 0.0, 1.0);
            if (amount > 0.001 && db[(size_t) b] > -60.0 && inRange > 0.0)
            {
                double sum = 0.0; int n = 0;
                for (int j = b - 6; j <= b + 6; ++j)
                    if (std::abs (j - b) > 1 && j >= 0 && j < kBands) { sum += db[(size_t) j]; ++n; }
                const double baseline = sum / std::max (1, n);
                const double excess = db[(size_t) b] - baseline - (5.0 - 4.5 * a);
                if (excess > 0.0)
                    target = std::min (excess * (0.7 + 1.6 * a), 4.0 + 14.0 * a) * inRange;
            }
            auto& c = cutDb[(size_t) b];
            c += (target > c ? 0.6 : 0.08) * (target - c);
            if (c < 0.01) c = 0.0;
            if (c > 0.0) any = true;

            if (std::abs (c - applied[(size_t) b]) > 0.05 || (c == 0.0 && applied[(size_t) b] != 0.0))
            {
                eq[(size_t) b].peak (fs, freq[(size_t) b], 7.0, -c);
                applied[(size_t) b] = c;
            }
        }
        active = any;
    }

    double fs = 48000, attC = 0, relC = 0, rangeLo = 900.0, rangeHi = 16000.0;
    std::array<double, kBands> freq {}, env {}, cutDb {}, applied {};
    std::array<Biquad, kBands> det, eq;
    int counter = 0;
    bool active = false;
};

//==============================================================================
// De-Reverb: nimmt Raumanteil aus der Aufnahme
// 4 Bänder (LR4-Weichen). Pro Band wird der Abklingvorgang nach jeder Silbe erkannt
// (Pegel fällt unter die gehaltene Spitze) und beschleunigt abgesenkt – Direktschall bleibt.
//==============================================================================
// DE-POP: Plosive (P/B-Wummer unter 150 Hz) und Mundklicks (kurze Spitzen über 2,5 kHz) automatisch glätten.
// 2 ms Lookahead; Bänder werden per Subtraktion getrennt (ohne Eingriff = exakt das Original).
class DePop
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate; D = std::max (1, (int) std::round (0.006 * fs));
        for (auto& d : line) d.prepare (D + 8);
        hpA.highPass (fs, 170); hpB.highPass (fs, 170); lpA.lowPass (fs, 3000); lpB.lowPass (fs, 3000); detLow.lowPass (fs, 150); detHp.highPass (fs, 2500); detMid.highPass (fs, 300);
        att = timeCoef (0.5, fs); rel = timeCoef (40.0, fs); fA = timeCoef (1.0, fs); fR = timeCoef (30.0, fs); sR = timeCoef (200.0, fs);
        rmsC = timeCoef (15.0, fs); cAtt = timeCoef (0.3, fs); sR = timeCoef (300.0, fs); cRel = timeCoef (4.0, fs);
        holdN = (int) (0.0025 * fs);
        reset();
    }
    void reset()
    {
        for (auto& d : line) d.reset();
        hpA.reset(); hpB.reset(); lpA.reset(); lpB.reset(); detLow.reset(); detHp.reset(); detMid.reset();
        eLow = eHigh = sLow = rms = 0; gL = gC = 0; hold = 0; popDb = 0; clickFlash = 0;
    }
    int latencySamples() const { return D; }

    inline void process (double& l, double& r, int numCh, double amount)
    {
        line[0].push (l); line[1].push (r);
        const double dl = line[0].readInt (D), dr = numCh > 1 ? line[1].readInt (D) : dl;
        if (amount <= 0.001 && gL < 1e-4 && gC < 1e-4) { l = dl; r = dr; return; }

        // Erkennung auf dem unverzögerten Signal
        const double x = numCh > 1 ? 0.5 * (l + r) : l;
        const double lo = std::abs (detLow.process (x, 0)), hi = detMid.process (x, 0);
        eLow += (lo > eLow ? fA : fR) * (lo - eLow);
        eHigh += (std::abs (hi) > eHigh ? fA : fR) * (std::abs (hi) - eHigh);
        sLow += sR * (lo - sLow);                      // Langzeit-Bass der Stimme (300 ms)
        const double ratio = eLow / (eHigh + 1e-6);
        const double thr = 2.6 - 1.4 * amount;
        double tL = 0.0;                                   // Anteil des Hochpass-Signals (0 = Original)
        if (eLow > 0.006 && ratio > thr && eLow > sLow * 1.8)
            tL = std::min (1.0, 0.45 + 0.55 * amount + 0.1 * (ratio / thr - 1.0));
        gL += (tL > gL ? att : rel) * (tL - gL);

        const double h = detHp.process (x, 0);
        rms += rmsC * (h * h - rms);
        const double k = 10.0 - 6.0 * amount;
        if (std::abs (h) > 0.004 && h * h > k * k * (rms + 1e-9)) { hold = holdN; clickFlash = 1.0; }
        const double tC = hold > 0 ? 0.6 + 0.4 * amount : 0.0;
        if (hold > 0) --hold;
        gC += (tC > gC ? cAtt : cRel) * (tC - gC);

        // weiches Überblenden zu gefilterten Varianten nur während Plosiv/Klick (sonst exakt das Original)
        auto fix = [&] (double v, int c)
        {
            const double hp = hpB.process (hpA.process (v, c), c);
            double y = v + gL * (hp - v);
            const double lp = lpB.process (lpA.process (y, c), c);
            return y + gC * (lp - y);
        };
        l = fix (dl, 0); r = numCh > 1 ? fix (dr, 1) : l;
        popDb = -24.0 * gL;
        clickFlash *= 0.9997;
    }
    double plosiveDb() const { return popDb; }
    double clickActivity() const { return clickFlash; }
private:
    double fs = 48000, att = 0, rel = 0, fA = 0, fR = 0, sR = 0, rmsC = 0, cAtt = 0, cRel = 0;
    double eLow = 0, eHigh = 0, sLow = 0, rms = 0, gL = 0, gC = 0, popDb = 0, clickFlash = 0;
    int D = 96, hold = 0, holdN = 120;
    std::array<DelayLine, 2> line;
    Biquad hpA, hpB, lpA, lpB, detLow, detHp, detMid;
};

//==============================================================================
// BREATH: Atmer erkennen (leise, rauschig, kaum Grundton-Energie, deutlich unter dem Gesangspegel)
// bipolar: links leiser (bis -24 dB), rechts betonen (bis +6 dB)
class BreathControl
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        lo.lowPass (fs, 1000); hiB.highPass (fs, 1500);
        eA = timeCoef (3.0, fs); eR = timeCoef (40.0, fs); gA = timeCoef (15.0, fs); gR = timeCoef (60.0, fs);
        pkDecay = 1.0 / fs;            // 1 dB/s
        reset();
    }
    void reset() { lo.reset(); hiB.reset(); eT = eL = eH = 0; ref = -30; g = 1; breathK = 0; }

    inline void process (double& l, double& r, int numCh, double amount)
    {
        const double x = numCh > 1 ? 0.5 * (l + r) : l;
        const double a = std::abs (x), al = std::abs (lo.process (x, 0)), ah = std::abs (hiB.process (x, 0));
        eT += (a > eT ? eA : eR) * (a - eT); eL += (al > eL ? eA : eR) * (al - eL); eH += (ah > eH ? eA : eR) * (ah - eH);
        const double lvl = gainToDb (eT);
        const bool voiced = eL > eH * 1.4;
        if (voiced && lvl > -45.0) ref = std::max (lvl, ref - pkDecay); else ref -= pkDecay * 0.25;
        const bool breath = ! voiced && lvl > -65.0 && lvl < ref - 12.0 && eH > eL * 0.8;
        breathK += (breath ? gA : gR) * ((breath ? 1.0 : 0.0) - breathK);
        if (std::abs (amount) < 0.001 && std::abs (g - 1.0) < 1e-4) return;
        const double tdb = amount < 0 ? 24.0 * amount : 6.0 * amount;
        g = dbToGain (tdb * breathK);
        l *= g; r *= g;
    }
    double gainDb() const { return gainToDb (g); }
    double breathiness() const { return breathK; }
private:
    double fs = 48000, eA = 0, eR = 0, gA = 0, gR = 0, pkDecay = 0, eT = 0, eL = 0, eH = 0, ref = -30, g = 1, breathK = 0;
    Biquad lo, hiB;
};

class DeReverb
{
public:
    static constexpr int kB = 4;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        x1.set (fs, 1500.0); x0.set (fs, 300.0); x2.set (fs, 5000.0);
        apLow.set (fs, 5000.0); apHigh.set (fs, 300.0); apLow2.set (fs, 5000.0); apHigh2.set (fs, 300.0);
        fastAtt = timeCoef (1.0, fs);  fastRel = timeCoef (12.0, fs);
        holdRel = timeCoef (350.0, fs);
        gSm = timeCoef (8.0, fs);
        reset();
    }
    void reset()
    {
        x0.reset(); x1.reset(); x2.reset(); apLow.reset(); apHigh.reset(); apLow2.reset(); apHigh2.reset();
        fast.fill (0.0); hold.fill (0.0); g.fill (1.0);
    }

    inline void process (double& l, double& r, int numCh, double amount)
    {
        if (amount <= 0.001) { reduction = 0.0; return; }
        double bl[kB], br[kB];
        splitBands (l, 0, bl);
        if (numCh > 1) splitBands (r, 1, br); else std::copy (bl, bl + kB, br);

        double maxRed = 0.0;
        for (int b = 0; b < kB; ++b)
        {
            const double s = std::max (std::abs (bl[b]), std::abs (br[b]));
            auto& f = fast[(size_t) b]; auto& h = hold[(size_t) b];
            f += (s > f ? fastAtt : fastRel) * (s - f);
            h = std::max (f, h + holdRel * (f - h));
            const double below = gainToDb (f + 1.0e-9) - gainToDb (h + 1.0e-9);      // <= 0 im Ausklang
            const double redDb = std::max (-(24.0 * amount), below * (1.5 * amount));  // Expansion des Ausklangs
            g[(size_t) b] += gSm * (dbToGain (redDb) - g[(size_t) b]);
            maxRed = std::max (maxRed, -gainToDb (g[(size_t) b]));
        }
        reduction += 0.01 * (maxRed - reduction);

        l = 0; r = 0;
        for (int b = 0; b < kB; ++b) { l += bl[b] * g[(size_t) b]; r += br[b] * g[(size_t) b]; }
        if (numCh < 2) r = l;
    }
    double reductionDb() const { return reduction; }

private:
    inline void splitBands (double x, int ch, double* out)
    {
        double lo, hi, ll, lh, hl, hh, t1, t2;
        x1.split (x, ch, lo, hi);
        x0.split (lo, ch, ll, lh);
        x2.split (hi, ch, hl, hh);
        // Phasenausgleich: jeder Zweig bekommt den Allpass der jeweils anderen Weiche
        apLow.split (ll, ch, t1, t2);  ll = t1 + t2;
        { double a, b2; apLow2.split (lh, ch, a, b2); lh = a + b2; }
        apHigh.split (hl, ch, t1, t2); hl = t1 + t2;
        { double a, b2; apHigh2.split (hh, ch, a, b2); hh = a + b2; }
        out[0] = ll; out[1] = lh; out[2] = hl; out[3] = hh;
    }

    double fs = 48000, fastAtt = 0, fastRel = 0, holdRel = 0, gSm = 0, reduction = 0;
    LR4 x0, x1, x2, apLow, apHigh, apLow2, apHigh2;
    std::array<double, kB> fast {}, hold {}, g {};
};

//==============================================================================
// PUSH-Kompressor: Downward + Upward kombiniert, Lookahead (wirkt wie 0 ms Attack),
// sehr kurzes Release mit Hold – laut, dicht, aber ohne Verzerrung.
class PushCompressor
{
public:
    static constexpr double kLookaheadMs = 2.0;
    static constexpr double kHoldMs      = 3.0;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        look = 2 * (int) std::round (0.5 * kLookaheadMs * 0.001 * fs);   // gerade Zahl
        for (auto& d : delay) d.prepare (look + 8);
        minFilter.prepare (look + (int) std::round (kHoldMs * 0.001 * fs));
        scHP1.highPass (fs, 120.0); scHP2.highPass (fs, 120.0);
        rmsC = timeCoef (10.0, fs);
        attC = timeCoef (kLookaheadMs / 5.0, fs);
        upDispC = timeCoef (80.0, fs);
        avgC = timeCoef (600.0, fs);               // adaptives Make-up gleitet weich
        inRmsC = timeCoef (30.0, fs);
        holdDecay = 1.0 / fs;                     // Referenzpegel fallen ~1 dB pro Sekunde (nur beim Singen)
        guardAtt = timeCoef (10.0, fs); guardRel = timeCoef (150.0, fs); netLoudC = timeCoef (400.0, fs);
        tailFastC = timeCoef (15.0, fs); tailSlowC = timeCoef (250.0, fs); tailSmC = timeCoef (120.0, fs);
        reset();
    }

    void reset()
    {
        for (auto& d : delay) d.reset();
        minFilter.reset(); scHP1.reset(); scHP2.reset();
        env = 0.0; pw = 1.0e-9; upDisp = 0.0;
        avgGr = 0.0; pkRefDb = -10.0; avgInit = false; netLoud = 0.0; inPw = 1.0e-9; inRefDb = -100.0; outRefDb = -100.0; guard = 0.0;
        tFast = tSlow = 1.0e-9; tail = 0.0; net = 0.0;
    }

    int latencySamples() const { return look; }

    // Statische Kennlinien (dB)
    static double downGain (double xDb, double push)
    {
        const double T = -10.0 - 32.0 * push;
        const double R = 1.5 + 18.5 * std::pow (push, 1.3);
        const double W = 10.0;
        const double d = xDb - T;
        if (2.0 * d < -W) return 0.0;
        if (2.0 * std::abs (d) <= W) return (1.0 / R - 1.0) * (d + W / 2.0) * (d + W / 2.0) / (2.0 * W);
        return (T + d / R) - xDb;
    }
    // refDb: Pegel der lauten Stellen dieser Spur. Angehoben wird nur Material, das höchstens
    // ~30 dB darunter liegt – Raumanteile, Ausklänge und Rauschen bleiben unberührt.
    static double upGain (double rmsDb, double push, double refDb = 0.0)
    {
        if (push <= 0.0) return 0.0;
        const double Tu = (-10.0 - 32.0 * push) - 4.0;                 // knapp unter der Downward-Schwelle
        const double Ru = 1.0 + 3.0 * push;
        if (rmsDb >= Tu) return 0.0;
        const double boost = std::min ((Tu - rmsDb) * (1.0 - 1.0 / Ru), 12.0 * push);
        const double gateAbs = clamp01 ((rmsDb + 60.0) / 10.0);
        const double gateRel = clamp01 ((rmsDb - (refDb - 30.0)) / 10.0);
        return boost * gateAbs * gateRel;
    }
    static double autoMakeup (double push) { return -1.0 * downGain (-10.0, push); }

    // Verarbeitet ein Stereo-Sample in place; push 0..1
    inline void process (double& l, double& r, int numCh, double push)
    {
        const double sl = scHP2.process (scHP1.process (l, 0), 0);
        const double sr = numCh > 1 ? scHP2.process (scHP1.process (r, 1), 1) : sl;
        const double pk = std::max (std::abs (sl), std::abs (sr));
        pw += rmsC * (0.5 * (sl * sl + sr * sr) - pw);

        const double m2 = 0.5 * (l * l + (numCh > 1 ? r * r : l * l));
        inPw += inRmsC * (m2 - inPw);
        const double inDb = gainToDb (std::sqrt (inPw));
        const bool singing = inDb > -45.0;
        if (singing) inRefDb = std::max (inDb, inRefDb - holdDecay); else inRefDb = std::max (inRefDb, inDb);   // in Pausen eingefroren

        const double down = downGain (gainToDb (pk), push);
        const double up   = upGain (gainToDb (std::sqrt (pw)), push, inRefDb);
        const double target = down + up;

        const double held = minFilter.process (target);
        const double relMs = 32.0 - 17.0 * push;                          // 32 .. 15 ms
        env += (held < env ? attC : timeCoef (relMs, fs)) * (held - env);

        upDisp += upDispC * (up - upDisp);
        downDisp = std::min (0.0, env - upDisp);

        // ---- Make-up: adaptiv (Mittel der echten Gain Reduction beim Singen), nie mehr als der statische Wert
        // Make-up passend zum Spitzenpegel DIESER Spur (statt fester -10-dB-Annahme)
        const double pkDb = gainToDb (pk);
        pkRefDb = singing ? std::max (pkDb, pkRefDb - holdDecay * 0.5) : std::max (pkRefDb, pkDb);
        if (! avgInit) { pkRefDb = -10.0; avgInit = true; }
        const double mkTarget = std::clamp (-downGain (pkRefDb, push) + 3.0 * push, 0.0, autoMakeup (push) + 3.0);
        avgGr += avgC * (mkTarget - avgGr);
        const double makeup = avgGr;

        // ---- Anti-Umkipp: leise Passagen dürfen nicht lauter herauskommen als die lauten
        // netLoud = typische Gesamtverstärkung auf lauten Stellen; leise Stellen werden so begrenzt,
        // dass ihr Ausgangspegel mindestens 2 dB unter dem der lauten Stellen bleibt.
        double proposed = env + makeup;
        if (singing && inDb > inRefDb - 6.0) netLoud += netLoudC * (proposed - netLoud);
        double over = 0.0;
        if (singing && inDb < inRefDb - 6.0)
        {
            const double cap = (inRefDb + netLoud - 2.0) - inDb;     // maximal erlaubte Verstärkung
            over = std::max (0.0, proposed - cap);
        }
        guard += (over > guard ? guardAtt : guardRel) * (over - guard);

        // ---- Tail Guard (dezent): fallende Phrasenenden nicht hochziehen, max. 4 dB
        tFast += tailFastC * (m2 - tFast); tSlow += tailSlowC * (m2 - tSlow);
        const double fall = gainToDb (std::sqrt (tSlow)) - gainToDb (std::sqrt (tFast));         // > 0 wenn der Pegel fällt
        const double tailTarget = (singing && inDb < inRefDb - 12.0) ? std::clamp ((fall - 4.0) / 10.0, 0.0, 1.0) * 4.0 * push : 0.0;
        tail += tailSmC * (tailTarget - tail);

        net = proposed - guard - tail;
        const double g = dbToGain (net);
        delay[0].push (l);
        l = delay[0].readInt (look) * g;
        if (numCh > 1) { delay[1].push (r); r = delay[1].readInt (look) * g; }
    }

    double netDb() const { return net; }          // tatsächliche Gesamtverstärkung inkl. Make-up
    double dbgMakeup() const { return avgGr; } double dbgGuard() const { return guard; } double dbgTail() const { return tail; } double dbgEnv() const { return env; } double dbgInRef() const { return inRefDb; } double dbgPkRef() const { return pkRefDb; }
    double downDb() const { return -downDisp; }   // positiv
    double upDb()   const { return upDisp; }      // positiv

private:
    double fs = 48000, rmsC = 0, attC = 0, upDispC = 0, avgC = 0, inRmsC = 0, holdDecay = 0, guardAtt = 0, guardRel = 0;
    double tailFastC = 0, tailSlowC = 0, tailSmC = 0;
    double env = 0, pw = 1.0e-9, upDisp = 0, downDisp = 0;
    double avgGr = 0, pkRefDb = -10, netLoud = 0, netLoudC = 0, inPw = 1.0e-9, inRefDb = -100, outRefDb = -100, guard = 0, tFast = 1.0e-9, tSlow = 1.0e-9, tail = 0, net = 0;
    bool avgInit = false;
    int look = 0;
    std::array<DelayLine, 2> delay;
    SlidingMin minFilter;
    Biquad scHP1, scHP2;
};

//==============================================================================
// Output-Limiter mit 1 ms Lookahead (Latenz immer konstant, auch wenn aus)
class OutputLimiter
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        look = 2 * (int) std::round (0.5 * 0.001 * fs);
        for (auto& d : delay) d.prepare (look + 8);
        minFilter.prepare (look + (int) std::round (0.0005 * fs));
        attC = timeCoef (0.2, fs);
        relC = timeCoef (80.0, fs);
        reset();
    }
    void reset() { for (auto& d : delay) d.reset(); minFilter.reset(); env = 0; }
    int latencySamples() const { return look; }

    inline void process (double& l, double& r, int numCh, bool enabled)
    {
        const double ceilDb = -0.5;
        const double pk = std::max (std::abs (l), numCh > 1 ? std::abs (r) : 0.0);
        const double target = enabled ? std::min (0.0, ceilDb - gainToDb (pk)) : 0.0;
        const double held = minFilter.process (target);
        env += (held < env ? attC : relC) * (held - env);
        const double g = dbToGain (env);
        const double c = dbToGain (ceilDb);

        delay[0].push (l); l = delay[0].readInt (look) * g;
        if (numCh > 1) { delay[1].push (r); r = delay[1].readInt (look) * g; }
        if (enabled) { l = std::clamp (l, -c, c); r = std::clamp (r, -c, c); }
    }
    double reductionDb() const { return -env; }

private:
    double fs = 48000, attC = 0, relC = 0, env = 0;
    int look = 0;
    std::array<DelayLine, 2> delay;
    SlidingMin minFilter;
};

} // namespace km
