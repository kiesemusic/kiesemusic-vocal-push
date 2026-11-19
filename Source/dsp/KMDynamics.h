// KieseMusic Vocal Push – Dynamik: Input-Rider, De-Esser, De-Harsh, Up/Down-Kompressor, Limiter
#pragma once
#include "KMDsp.h"

namespace km
{

//==============================================================================
// Input-Rider: gleicht laute/leise Passagen langsam auf ca. -18 dBFS RMS an
class InputRider
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        rmsC = timeCoef (300.0, fs);
        gC   = timeCoef (400.0, fs);
        fadeC = timeCoef (50.0, fs);
        reset();
    }
    void reset() { pw = 1.0e-6; gDb = 0.0; amt = 0.0; }

    // liefert Gain (linear) für dieses Sample
    inline double process (double monoIn, bool enabled)
    {
        amt += fadeC * ((enabled ? 1.0 : 0.0) - amt);
        pw += rmsC * (monoIn * monoIn - pw);
        const double lvl = gainToDb (std::sqrt (pw));
        if (lvl > -50.0)                                  // nur bei Gesang reiten, Pausen einfrieren
        {
            const double target = std::clamp (-18.0 - lvl, -12.0, 12.0);
            gDb += gC * (target - gDb);
        }
        return dbToGain (gDb * amt);
    }
    double currentDb() const { return gDb * amt; }

private:
    double fs = 48000, rmsC = 0, gC = 0, fadeC = 0, pw = 1.0e-6, gDb = 0, amt = 0;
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
// 24 schmalbandige Detektoren (1,2 – 14 kHz). Jedes Band wird mit seiner spektralen
// Nachbarschaft verglichen; nur Resonanzen, die herausstechen, werden mit einem
// schmalen dynamischen Notch abgesenkt. Breitbandige Höhen bleiben unangetastet.
class DeHarsh
{
public:
    static constexpr int kBands = 24;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        const double fLo = 1200.0, fHi = std::min (14000.0, 0.42 * fs);
        for (int b = 0; b < kBands; ++b)
        {
            freq[(size_t) b] = fLo * std::pow (fHi / fLo, b / double (kBands - 1));
            det[(size_t) b].bandPass (fs, freq[(size_t) b], 6.0);
            cutDb[(size_t) b] = 0.0;
            eq[(size_t) b].peak (fs, freq[(size_t) b], 5.0, 0.0);
        }
        attC = timeCoef (1.5, fs);
        relC = timeCoef (50.0, fs);
        reset();
    }

    void reset()
    {
        for (auto& d : det) d.reset();
        for (auto& e : eq) e.reset();
        env.fill (0.0); cutDb.fill (0.0); applied.fill (0.0);
        counter = 0;
    }

    inline void process (double& l, double& r, int numCh, double amount)
    {
        const double m = (numCh > 1) ? 0.5 * (l + r) : l;
        for (int b = 0; b < kBands; ++b)
        {
            const double s = std::abs (det[(size_t) b].process (m, 0));
            auto& e = env[(size_t) b];
            e += (s > e ? attC : relC) * (s - e);
        }

        if (++counter >= kUpdate)
        {
            counter = 0;
            updateCuts (amount);
        }

        if (active)
        {
            for (int b = 0; b < kBands; ++b)
            {
                l = eq[(size_t) b].process (l, 0);
                if (numCh > 1) r = eq[(size_t) b].process (r, 1);
            }
        }
    }

    const std::array<double, kBands>& cuts() const { return cutDb; }
    double maxCutDb() const { return *std::max_element (cutDb.begin(), cutDb.end()); }

private:
    static constexpr int kUpdate = 32;

    void updateCuts (double amount)
    {
        std::array<double, kBands> db {};
        for (int b = 0; b < kBands; ++b) db[(size_t) b] = gainToDb (env[(size_t) b]);

        bool any = false;
        for (int b = 0; b < kBands; ++b)
        {
            double target = 0.0;
            if (amount > 0.001 && db[(size_t) b] > -55.0)
            {
                double sum = 0.0; int n = 0;
                for (int j = b - 4; j <= b + 4; ++j)
                    if (j != b && j >= 0 && j < kBands) { sum += db[(size_t) j]; ++n; }
                const double baseline = sum / std::max (1, n);
                const double excess = db[(size_t) b] - baseline - (6.0 - 4.5 * amount);
                if (excess > 0.0)
                    target = std::min (excess * (0.6 + 0.8 * amount), 3.0 + 9.0 * amount);
            }
            auto& c = cutDb[(size_t) b];
            c += (target > c ? 0.6 : 0.08) * (target - c);
            if (c < 0.01) c = 0.0;
            if (c > 0.0) any = true;

            if (std::abs (c - applied[(size_t) b]) > 0.05)
            {
                eq[(size_t) b].peak (fs, freq[(size_t) b], 5.0, -c);
                applied[(size_t) b] = c;
            }
        }
        active = any;
        if (! any) for (auto& e : eq) e.reset();
    }

    double fs = 48000, attC = 0, relC = 0;
    std::array<double, kBands> freq {}, env {}, cutDb {}, applied {};
    std::array<Biquad, kBands> det, eq;
    int counter = 0;
    bool active = false;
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
        reset();
    }

    void reset()
    {
        for (auto& d : delay) d.reset();
        minFilter.reset(); scHP1.reset(); scHP2.reset();
        env = 0.0; pw = 1.0e-9; upDisp = 0.0;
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
    static double upGain (double rmsDb, double push)
    {
        if (push <= 0.0) return 0.0;
        const double Tu = (-10.0 - 32.0 * push) - 4.0;                 // knapp unter der Downward-Schwelle
        const double Ru = 1.0 + 3.0 * push;
        if (rmsDb >= Tu) return 0.0;
        const double boost = std::min ((Tu - rmsDb) * (1.0 - 1.0 / Ru), 20.0 * push);
        const double gate  = clamp01 ((rmsDb + 72.0) / 10.0);           // Rauschen nicht hochziehen
        return boost * gate;
    }
    static double autoMakeup (double push) { return -1.0 * downGain (-10.0, push); }

    // Verarbeitet ein Stereo-Sample in place; push 0..1
    inline void process (double& l, double& r, int numCh, double push)
    {
        const double sl = scHP2.process (scHP1.process (l, 0), 0);
        const double sr = numCh > 1 ? scHP2.process (scHP1.process (r, 1), 1) : sl;
        const double pk = std::max (std::abs (sl), std::abs (sr));
        pw += rmsC * (0.5 * (sl * sl + sr * sr) - pw);

        const double down = downGain (gainToDb (pk), push);
        const double up   = upGain (gainToDb (std::sqrt (pw)), push);
        const double target = down + up;

        const double held = minFilter.process (target);
        const double relMs = 32.0 - 17.0 * push;                          // 32 .. 15 ms
        env += (held < env ? attC : timeCoef (relMs, fs)) * (held - env);

        upDisp += upDispC * (up - upDisp);
        downDisp = std::min (0.0, env - upDisp);

        const double g = dbToGain (env + autoMakeup (push));
        delay[0].push (l);
        l = delay[0].readInt (look) * g;
        if (numCh > 1) { delay[1].push (r); r = delay[1].readInt (look) * g; }
    }

    double downDb() const { return -downDisp; }   // positiv
    double upDb()   const { return upDisp; }      // positiv

private:
    double fs = 48000, rmsC = 0, attC = 0, upDispC = 0;
    double env = 0, pw = 1.0e-9, upDisp = 0, downDisp = 0;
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
