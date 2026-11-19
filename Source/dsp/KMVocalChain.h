// KieseMusic Vocal Push – komplette Signalkette
//
//  IN ─┬─ Rider ─ De-Ess ─ De-Harsh ─ PUSH (Up+Down, Lookahead) ─ TONE ─ BODY ─ SAT ─ LOFI ─ DOUBLER ─ GAIN ─┐
//      └──────────────── Dry (latenzausgeglichen) ──────────────────────────────────────────────── MIX ───┤
//                                                                          ┌── Delay (Ducking) ──────────┤
//                                                                          └── Reverb (Ducking) ─────────┴─ Limiter ─ OUT
#pragma once
#include "KMDynamics.h"
#include "KMColor.h"
#include "KMSpace.h"

namespace km
{

struct ChainParams
{
    float push = 0.5f, gainDb = 0.0f, tone = 0.0f, body = 0.0f, mix = 1.0f;
    bool  rider = false, limiter = true;
    float deess = 0.0f, deharsh = 0.0f;
    int   satType = 0;  float satAmt = 0.0f;
    int   lofiType = 0; float lofiAmt = 0.7f;
    float width = 0.0f;
    bool  dlyOn = false; int dlyType = 0, dlyDiv = 3; float dlyFb = 0.35f, dlyMix = 0.25f, dlyDuck = 0.5f;
    bool  revOn = false; int revType = 1;             float revSize = 0.5f, revMix = 0.2f, revDuck = 0.5f;
    double bpm = 120.0;
};

struct ChainMeters
{
    float grDownDb = 0, upDb = 0, riderDb = 0, deessDb = 0, limitDb = 0;
    float satActivity = 0, lofiLevel = 0, dlyLevel = 0, dlyDuckDb = 0, revLevel = 0, revDuckDb = 0;
    float inPeak = 0, outPeak = 0;
    std::array<float, DeHarsh::kBands> harshCuts {};
};

class VocalChain
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        rider.prepare (fs); deEss.prepare (fs); deHarsh.prepare (fs); comp.prepare (fs);
        tone.prepare (fs); body.prepare (fs); sat.prepare (fs); lofi.prepare (fs); doubler.prepare (fs);
        delay.prepare (fs); reverb.prepare (fs); limiter.prepare (fs);
        for (auto& d : dryDelay) d.prepare (comp.latencySamples() + 8);
        smoothC = timeCoef (20.0, fs);
        snap = true;
        reset();
    }

    void reset()
    {
        rider.reset(); deEss.reset(); deHarsh.reset(); comp.reset(); tone.reset();
        sat.reset(); lofi.reset(); doubler.reset(); delay.reset(); reverb.reset(); limiter.reset();
        for (auto& d : dryDelay) d.reset();
        dlyFade = revFade = 0.0;
    }

    int latencySamples() const { return comp.latencySamples() + limiter.latencySamples(); }

    void setParams (const ChainParams& p) { target = p; }

    void process (float* const* ch, int numCh, int n)
    {
        numCh = std::min (numCh, 2);
        const auto& p = target;
        if (snap) { push = p.push; gainDb = p.gainDb; mix = p.mix; snap = false; }

        tone.update (p.tone);
        body.update (p.body);
        lofi.setType (p.lofiType);
        delay.setType (p.dlyType);
        reverb.configure (p.revType, p.revSize);
        const double fadeStep = 1.0 / (0.02 * fs);

        double inPk = 0, outPk = 0;
        for (int i = 0; i < n; ++i)
        {
            push   += smoothC * (p.push - push);
            gainDb += smoothC * (p.gainDb - gainDb);
            mix    += smoothC * (p.mix - mix);

            double l = ch[0][i], r = numCh > 1 ? ch[1][i] : l;
            inPk = std::max (inPk, std::max (std::abs (l), std::abs (r)));
            const double dryL = l, dryR = r;

            // --- Dynamik / Clean-up
            const double rg = rider.process (numCh > 1 ? 0.5 * (l + r) : l, p.rider);
            l *= rg; r *= rg;
            deEss.process (l, r, numCh, p.deess);
            deHarsh.process (l, r, numCh, p.deharsh);
            comp.process (l, r, numCh, push);

            // --- Klangfarbe
            l = body.process (tone.process (l, 0), 0);
            if (numCh > 1) r = body.process (tone.process (r, 1), 1);
            l = sat.process (l, 0, p.satType, p.satAmt);
            if (numCh > 1) r = sat.process (r, 1, p.satType, p.satAmt);
            lofi.process (l, r, numCh, p.lofiAmt);
            doubler.process (l, r, numCh, p.width);

            const double g = dbToGain (gainDb);
            l *= g; r *= g;

            // --- Parallel-Mix mit latenzausgeglichenem Dry
            dryDelay[0].push (dryL); dryDelay[1].push (dryR);
            const double dL = dryDelay[0].readInt (comp.latencySamples());
            const double dR = dryDelay[1].readInt (comp.latencySamples());
            double mL = dL + mix * (l - dL);
            double mR = dR + mix * (r - dR);

            // --- Raum (parallel)
            double oL = mL, oR = mR;
            dlyFade = std::clamp (dlyFade + (p.dlyOn ? fadeStep : -fadeStep), 0.0, 1.0);
            revFade = std::clamp (revFade + (p.revOn ? fadeStep : -fadeStep), 0.0, 1.0);
            if (dlyFade > 0.0)
                delay.process (mL, mR, numCh, oL, oR, p.bpm, p.dlyDiv, p.dlyFb, p.dlyMix * dlyFade, p.dlyDuck);
            if (revFade > 0.0)
                reverb.process (mL, mR, numCh, oL, oR, p.revMix * revFade, p.revDuck);

            limiter.process (oL, oR, numCh, p.limiter);

            ch[0][i] = (float) oL;
            if (numCh > 1) ch[1][i] = (float) oR;
            outPk = std::max (outPk, std::max (std::abs (oL), std::abs (oR)));
        }

        meters.grDownDb = (float) comp.downDb();
        meters.upDb     = (float) comp.upDb();
        meters.riderDb  = (float) rider.currentDb();
        meters.deessDb  = (float) deEss.reductionDb();
        meters.limitDb  = (float) limiter.reductionDb();
        meters.satActivity = (float) sat.activity();
        meters.lofiLevel = (float) lofi.level();
        meters.dlyLevel  = (float) (dlyFade > 0 ? delay.wetLevel() : 0.0);
        meters.dlyDuckDb = (float) (dlyFade > 0 ? delay.duckDb() : 0.0);
        meters.revLevel  = (float) (revFade > 0 ? reverb.wetLevel() : 0.0);
        meters.revDuckDb = (float) (revFade > 0 ? reverb.duckDb() : 0.0);
        meters.inPeak = (float) inPk; meters.outPeak = (float) outPk;
        const auto& c = deHarsh.cuts();
        for (size_t b = 0; b < c.size(); ++b) meters.harshCuts[b] = (float) c[b];
    }

    const ChainMeters& getMeters() const { return meters; }

private:
    double fs = 48000, smoothC = 0.001, push = 0.5, gainDb = 0, mix = 1, dlyFade = 0, revFade = 0;
    bool snap = true;
    ChainParams target;
    ChainMeters meters;

    InputRider rider; DeEsser deEss; DeHarsh deHarsh; PushCompressor comp;
    ToneShaper tone; BodyShelf body; Saturator sat; Lofi lofi; Doubler doubler;
    TempoDelay delay; FdnReverb reverb; OutputLimiter limiter;
    std::array<DelayLine, 2> dryDelay;
};

} // namespace km
