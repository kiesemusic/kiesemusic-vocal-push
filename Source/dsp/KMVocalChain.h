// KieseMusic Vocal Push – Signalkette v8
//
// CORE (2x Oversampling):
//  IN ─┬─ [CLEAN UP: Rider ─ De-Ess ─ De-Harsh ─ De-Reverb] ─ PUSH (Up+Down, Lookahead) ─ GAIN
//      │   ─ [COLOR: TONE ─ BODY ─ SAT ─ LOFI ─ DOUBLER] ──────────────────────────────┐
//      └──────────────── Dry (latenzausgeglichen) ─────────────────────────── MIX ─────┘
// POST (Basis-Samplerate):
//  ─ CREATIVE (Layer) ─ [SPACE: Delay ┬ Reverb, Ducking] ─ Limiter ─ OUT
#pragma once
#include "KMDynamics.h"
#include "KMCompModes.h"
#include "KMVelvet.h"
#include "KMHarmonicFx.h"
#include "KMColor.h"
#include "KMCreative.h"

namespace km
{

struct ChainParams
{
    float push = 0.5f, gainDb = 0.0f, tone = 0.0f, body = 0.0f, mix = 1.0f, outputDb = 0.0f;
    float lift = 0.0f, tame = 0.0f;
    bool  limiter = true, cleanOn = true, colorOn = true, spaceOn = true, satOn = true, lofiOn = false, dblOn = true;
    float deess = 0.0f, deharsh = 0.0f, dereverb = 0.0f, depop = 0.0f, breath = 0.0f, harshLo = 1000.0f, harshHi = 15000.0f;
    bool chainOn = true;
    bool  compOn = true;  // false = Kompressor überbrücken (Harmonien haben eigene Kompression pro Stimme)
    int   compType = 0;   // 0 = PUSH, 1 = OPTO, 2 = VELVET (Auswahl-Reihenfolge im Plugin: VELVET, PUSH, OPTO)
    int   satType = 0;  float satAmt = 0.0f;
    int   lofiType = 0; float lofiAmt = 0.7f;   // lofiType: 0 = PHONE ... 4 = COMMS
    float width = 0.0f;
    bool  dlyOn = false; int dlyType = 0, dlyDiv = 3; float dlyFb = 0.35f, dlyMix = 0.25f, dlyDuck = 0.5f, dlyWidth = 1.0f;
    bool  revOn = false; int revType = 1;             float revSize = 0.5f, revMix = 0.2f, revDuck = 0.5f;
    CreativeParams creative;
    double bpm = 120.0;
};

struct ChainMeters
{
    float grDownDb = 0, upDb = 0, netDb = 0, riderDb = 0, deessDb = 0, dereverbDb = 0, limitDb = 0;
    float satActivity = 0, lofiLevel = 0, dlyLevel = 0, dlyDuckDb = 0, revLevel = 0, revDuckDb = 0;
    float inPeak = 0, outPeak = 0, popDb = 0, clickAct = 0, breathDb = 0, breathK = 0;
    std::array<float, DeHarsh::kBands> harshCuts {};
    CreativeMeters creative;
};

//==============================================================================
class CoreChain
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        rider.prepare (fs); dePop.prepare (fs); breath.prepare (fs); deEss.prepare (fs); popDeEss.prepare (fs); deHarsh.prepare (fs); deReverb.prepare (fs); comp.prepare (fs); opto.prepare (fs); velvet.prepare (fs);
        for (auto& d : altDelay) d.prepare (compLatency() + 8);
        for (auto& d : pushDelay) d.prepare (compLatency() + 8);
        for (auto& d : velDelay) d.prepare (compLatency() + 8);
        for (auto& d : bypDelay) d.prepare (compLatency() + 8);
        tone.prepare (fs); body.prepare (fs); sat.prepare (fs); lofi.prepare (fs); doubler.prepare (fs);
        for (auto& d : dryDelay) d.prepare (latencySamples() + 8);
        for (auto& d : riderBypass) d.prepare (cleanLatency() + 8);
        smoothC = timeCoef (20.0, fs);
        fadeStep = 1.0 / (0.02 * fs);
        lvlC = timeCoef (5000.0, fs); trimC = timeCoef (1500.0, fs);
        levRmsC = timeCoef (25.0, fs); levRefC = timeCoef (4000.0, fs); levAtt = timeCoef (12.0, fs); levRel = timeCoef (300.0, fs);
        levHp.highPass (fs, 150.0); levLp.lowPass (fs, 2500.0);
        snap = true;
        reset();
    }
    void reset()
    {
        rider.reset(); dePop.reset(); breath.reset(); deEss.reset(); popDeEss.reset(); deHarsh.reset(); deReverb.reset(); comp.reset(); opto.prepare (fs); velvet.prepare (fs); for (auto& d : altDelay) d.reset(); for (auto& d : pushDelay) d.reset(); for (auto& d : velDelay) d.reset(); for (auto& d : bypDelay) d.reset(); tone.reset();
        sat.reset(); lofi.reset(); doubler.reset();
        for (auto& d : dryDelay) d.reset();
        for (auto& d : riderBypass) d.reset();
    }
    InputRider& inputRider() { return rider; }
    double extremeRef() const { return ratio0; }
    int cleanLatency() const { return rider.latencySamples() + dePop.latencySamples(); }
    int compLatency() const { return std::max (comp.latencySamples(), velvet.latencySamples()); }
    int latencySamples() const { return compLatency() + cleanLatency(); }
    void setParams (const ChainParams& p) { target = p; }

    void process (float* const* ch, int numCh, int n, ChainMeters& m)
    {
        numCh = std::min (numCh, 2);
        const auto& p = target;
        if (snap) { push = p.push; gainDb = p.gainDb; mix = p.mix; cleanK = p.cleanOn; colorK = p.colorOn; chainK = p.chainOn; compK = p.compOn ? 1.0 : 0.0; for (int t = 0; t < 3; ++t) typeW[t] = p.compType == t ? 1.0 : 0.0; snap = false; }
        tone.update (p.tone); body.update (p.body); lofi.setType (p.lofiOn ? p.lofiType + 1 : 0);

        double inPk = 0;
        for (int i = 0; i < n; ++i)
        {
            push   += smoothC * (p.push - push);
            gainDb += smoothC * (p.gainDb - gainDb);
            mix    += smoothC * (p.mix - mix);
            cleanK = std::clamp (cleanK + (p.cleanOn ? fadeStep : -fadeStep), 0.0, 1.0);
            colorK = std::clamp (colorK + (p.colorOn ? fadeStep : -fadeStep), 0.0, 1.0);
            chainK = std::clamp (chainK + (p.chainOn ? fadeStep : -fadeStep), 0.0, 1.0);   // VOCAL CHAIN Bypass

            double l = ch[0][i], r = numCh > 1 ? ch[1][i] : l;
            inPk = std::max (inPk, std::max (std::abs (l), std::abs (r)));
            const double dryL = l, dryR = r;

            // --- CLEAN UP
            {
                // Rider-Lookahead liegt immer im Pfad (konstante Latenz), auch wenn CLEAN UP aus ist
                double ul = l, ur = r;
                riderBypass[0].push (ul); riderBypass[1].push (ur);
                ul = riderBypass[0].readInt (cleanLatency()); ur = riderBypass[1].readInt (cleanLatency());
                double cl = l, cr = r;
                dePop.process (cl, cr, numCh, p.depop);          // Plosive & Klicks zuerst
                rider.process (cl, cr, numCh, p.lift, p.tame);
                breath.process (cl, cr, numCh, p.breath);
                deEss.process (cl, cr, numCh, p.deess);
                deHarsh.setRange (p.harshLo, p.harshHi);
                deHarsh.process (cl, cr, numCh, p.deharsh);
                deReverb.process (cl, cr, numCh, p.dereverb);
                l = ul + cleanK * (cl - ul); r = ur + cleanK * (cr - ur);
            }

            // --- MAIN
            // Kompressor-Typ: alle laufen mit (warm), Umschalten blendet weich über; gleiche Latenz wie PUSH
            if (p.compType == 2 && typeW[2] <= 0.0) { velvet.prepare (fs); for (auto& d : velDelay) d.reset(); }   // VELVET frisch starten
            for (int t = 0; t < 3; ++t) typeW[t] = std::clamp (typeW[t] + (p.compType == t ? fadeStep : -fadeStep), 0.0, 1.0);
            {
                const int cl = compLatency();
                // EXTREME (PUSH über 100 %): bis 100 % unverändert; darüber eine ruhige Nivellierstufe dahinter
                const double pc = std::min (push, 1.0), ex = std::clamp (push - 1.0, 0.0, 1.0);
                double pl = l, pr = r, ol = l, orr = r, vl = l, vr = r;
                comp.process (pl, pr, numCh, pc);
                opto.process (ol, orr, pc);
                pushDelay[0].push (pl); pushDelay[1].push (pr);
                altDelay[0].push (typeW[1] * ol);
                altDelay[1].push (typeW[1] * orr);
                double outL = typeW[0] * pushDelay[0].readInt (cl - comp.latencySamples()) + altDelay[0].readInt (cl);
                double outR = typeW[0] * pushDelay[1].readInt (cl - comp.latencySamples()) + altDelay[1].readInt (cl);
                if (typeW[2] > 0.0)
                {
                    if (numCh < 2) vr = vl;
                    velvet.setAmount (pc);
                    velvet.process (vl, vr);
                    velDelay[0].push (vl); velDelay[1].push (vr);
                    outL += typeW[2] * velDelay[0].readInt (cl - velvet.latencySamples());
                    outR += typeW[2] * velDelay[1].readInt (cl - velvet.latencySamples());
                }
                // EXTREME: ruhige Nivellierstufe (misst nur den Vokalbereich, Zischlaute/Plosive lösen nichts aus),
                // danach träger Pegelabgleich auf die Lautstärke bei 100 %
                if (ex > 0.0 || levG < 0.999) levelerProcess (outL, outR, ex);
                {
                    const double in2 = l * l + r * r, out2 = outL * outL + outR * outR;
                    if (in2 > 2.0e-5) { inLvl += lvlC * (in2 - inLvl); preLvl += lvlC * (out2 - preLvl); }
                    const double r0 = ratio0 > 0.0 ? ratio0 : kRatio0[std::clamp (p.compType, 0, 2)];
                    double tg = 1.0;
                    if (ex <= 0.0) { if (inLvl > 1.0e-6) ratio0 = ratio0 < 0.0 ? preLvl / inLvl : ratio0 + 0.5 * lvlC * (preLvl / inLvl - ratio0); }
                    else if (preLvl > 1.0e-9 && inLvl > 1.0e-9) tg = std::clamp (std::sqrt (r0 * inLvl / preLvl) * dbToGain (0.5 * ex), 0.25, 4.0);
                    trimG += trimC * (tg - trimG);
                    outL *= trimG; outR *= trimG;
                }
                // Überbrücken (gleiche Laufzeit): verzögertes Eingangssignal statt Kompressor
                bypDelay[0].push (l); bypDelay[1].push (r);
                compK = std::clamp (compK + (p.compOn ? fadeStep : -fadeStep), 0.0, 1.0);
                const double bl = bypDelay[0].readInt (cl), br = bypDelay[1].readInt (cl);
                l = bl + compK * (outL - bl); r = br + compK * (outR - br);
            }
            const double g = dbToGain (gainDb);

            // --- COLOR
            if (colorK > 0.0)
            {
                double cl = body.process (tone.process (l, 0), 0);
                double cr = numCh > 1 ? body.process (tone.process (r, 1), 1) : cl;
                const float sa = p.satOn ? p.satAmt : 0.0f;
                cl = sat.process (cl, 0, p.satType, sa);
                if (numCh > 1) cr = sat.process (cr, 1, p.satType, sa);
                // POP EDGE: eigener De-Esser, der mit der Effektintensität stärker wird
                popDeEss.process (cl, cr, numCh, p.satType == Saturator::PopEdge ? std::min (1.0, 0.25 + 0.85 * sa) * (sa > 0.001f ? 1.0 : 0.0) : 0.0);
                lofi.process (cl, cr, numCh, p.lofiAmt);
                doubler.process (cl, cr, numCh, p.dblOn ? p.width : 0.0f);
                l += colorK * (cl - l); r += colorK * (cr - r);
            }
            l *= g; r *= g;

            // --- Parallel-Mix mit latenzausgeglichenem Dry
            dryDelay[0].push (dryL); dryDelay[1].push (dryR);
            const double dL = dryDelay[0].readInt (latencySamples());
            const double dR = dryDelay[1].readInt (latencySamples());
            const double wet = mix * chainK;
            l = dL + wet * (l - dL);
            r = dR + wet * (r - dR);

            ch[0][i] = (float) l;
            if (numCh > 1) ch[1][i] = (float) r;
        }

        if (p.compType == 2)      { const double vg = velvet.lastGain(); m.grDownDb = (float) std::max (0.0, -vg); m.upDb = (float) std::max (0.0, vg); m.netDb = (float) vg; }
        else if (p.compType == 1) { m.grDownDb = (float) opto.reductionDb();  m.upDb = 0.0f; m.netDb = (float) opto.gainDb(); }
        else { m.grDownDb = (float) comp.downDb(); m.upDb = (float) comp.upDb(); m.netDb = (float) comp.netDb(); }
        m.riderDb = (float) rider.currentDb(); m.deessDb = (float) deEss.reductionDb(); m.popDb = (float) dePop.plosiveDb(); m.clickAct = (float) dePop.clickActivity();
        m.breathDb = (float) breath.gainDb(); m.breathK = (float) breath.breathiness(); m.dereverbDb = (float) deReverb.reductionDb();
        m.satActivity = (float) sat.activity(); m.lofiLevel = (float) lofi.level();
        m.inPeak = (float) inPk;
        const auto& c = deHarsh.cuts();
        for (size_t b = 0; b < c.size(); ++b) m.harshCuts[b] = (float) c[b];
    }

private:
    double fs = 48000, smoothC = 0.001, fadeStep = 0.001, push = 0.5, gainDb = 0, mix = 1, cleanK = 1, colorK = 1, chainK = 1;
    bool snap = true;
    ChainParams target;
    InputRider rider; DePop dePop; BreathControl breath; DeEsser deEss, popDeEss; DeHarsh deHarsh; DeReverb deReverb; PushCompressor comp; comp::Opto opto; Velvet velvet;
    std::array<DelayLine, 2> pushDelay, velDelay, bypDelay; double compK = 1.0;
    static constexpr double kRatio0[3] = { 3.5, 8.9, 2.0 };   // typischer Pegel 100 % / Eingang je Kompressor (falls direkt mit EXTREME gestartet)
    // Nivellierstufe für EXTREME: RMS im Vokalbereich (150 Hz – 2,5 kHz), weiche Kennlinie, langsames Release
    double levPw = 1.0e-9, levRef = -30.0, levGr = 0.0, levG = 1.0, inLvl = 0.0, preLvl = 0.0, ratio0 = -1.0, trimG = 1.0, lvlC = 0.0, trimC = 0.0;
    double levRmsC = 0.0, levRefC = 0.0, levAtt = 0.0, levRel = 0.0;
    Biquad levHp, levLp;
    void levelerProcess (double& l, double& r, double ex)
    {
        const double m = 0.5 * (l + r);
        const double sc = levLp.process (levHp.process (m, 0), 0);
        levPw += levRmsC * (sc * sc - levPw);
        const double x = 10.0 * std::log10 (levPw + 1.0e-12) + 3.0;
        if (x > -50.0) levRef += levRefC * (x - levRef);              // typischer Pegel beim Singen (einige Sekunden)
        const double T = levRef - 1.0 - 7.0 * ex, R = 1.0 + 5.0 * ex, W = 10.0, d = x - T;
        double gr = 0.0;
        if (2.0 * d > W) gr = d - d / R;
        else if (2.0 * d > -W) gr = (1.0 - 1.0 / R) * (d + 0.5 * W) * (d + 0.5 * W) / (2.0 * W);
        // Konsonanten und Pausen (wenig Vokal-Energie): Verstärkung einfrieren, sonst springt der nächste Vokal hoch
        if (x > levRef - 6.0) levGr += (gr > levGr ? levAtt : levRel) * (gr - levGr);
        levG = dbToGain (-levGr);
        l *= levG; r *= levG;
    }
    std::array<DelayLine, 2> altDelay; double typeW[3] = { 1.0, 0.0, 0.0 };
    ToneShaper tone; BodyShelf body; Saturator sat; Lofi lofi; Doubler doubler;
    std::array<DelayLine, 2> dryDelay, riderBypass;
};

//==============================================================================
class PostChain
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        creative.prepare (fs); delay.prepare (fs); reverb.prepare (fs); limiter.prepare (fs); hfx.prepare (fs);
        for (auto& d : harmDelay) d.prepare ((int) (9.0 * fs));
        fadeStep = 1.0 / (0.02 * fs);
        outC = timeCoef (20.0, fs); outG = 1.0;
        reset();
    }
    void reset() { creative.reset(); delay.reset(); reverb.reset(); limiter.reset(); hfx.reset(); dlyFade = revFade = 0; for (auto& d : harmDelay) d.reset(); }

    // Latenz = Limiter + Creative-Lookahead (nur wenn Tonhöhen-Layer oder Reverse PRE aktiv)
    int latencySamples() const { return limiter.latencySamples() + creative.currentLookahead(); }

    void setParams (const ChainParams& p) { target = p; creative.setParams (p.creative); }
    // HARMONIC FX (ARA EXTENDED): ersetzt Delay bzw. Hall durch die Harmonie-Versionen
    void setHarmonicFx (const hfx::Context& c, const hfx::DelayParams& d, const hfx::ReverbParams& r) { hfxAny = d.on || r.on; hfxOn = hfxAny || hfxTail > 0; hfx.setBlock (c, d, r); }
    const hfx::Meters& harmonicMeters() const { return hfx.meters(); }
    void setFxOnly (bool b) { fxOnly = b; }

    // hL/hR (optional): Harmonien, werden nach Creative (gleich verzögert) dazugemischt – vor Delay und Hall
    // muteLead: Leadstimme hier stumm (nur der Chor geht in Delay/Hall weiter)
    void process (float* const* ch, int numCh, int n, ChainMeters& m, const float* hL = nullptr, const float* hR = nullptr, bool muteLead = false, const float* sc = nullptr)
    {
        numCh = std::min (numCh, 2);
        const auto& p = target;
        delay.setType (p.dlyType);
        reverb.configure (p.revType, p.revSize);
        double outPk = 0;

        for (int i = 0; i < n; ++i)
        {
            double l = ch[0][i], r = numCh > 1 ? ch[1][i] : l;
            creative.process (l, r, numCh);
            const double leadMono = numCh > 1 ? 0.5 * (l + r) : l;     // nur die Hauptstimme für HARMONIC FX (auch wenn sie stumm ist)
            leadGain += 0.0015 * ((muteLead ? 0.0 : 1.0) - leadGain);
            l *= leadGain; r *= leadGain;
            harmDelay[0].push (hL ? hL[i] : 0.0f); harmDelay[1].push (hR ? hR[i] : 0.0f);
            if (hL != nullptr || hasHarm)
            {
                const int Lc = creative.currentLookahead();
                const double a = Lc > 0 ? harmDelay[0].readInt (Lc) : (hL ? hL[i] : 0.0), b = Lc > 0 ? harmDelay[1].readInt (Lc) : (hR ? hR[i] : 0.0);
                l += a; if (numCh > 1) r += b; else l += b;
            }

            double oL = l, oR = r;
            dlyFade = std::clamp (dlyFade + ((p.dlyOn && p.spaceOn && p.chainOn) ? fadeStep : -fadeStep), 0.0, 1.0);
            revFade = std::clamp (revFade + ((p.revOn && p.spaceOn && p.chainOn) ? fadeStep : -fadeStep), 0.0, 1.0);
            if (dlyFade > 0.0) delay.process (l, r, numCh, oL, oR, p.bpm, p.dlyDiv, p.dlyFb, p.dlyMix * dlyFade, p.dlyDuck, p.dlyWidth);
            if (revFade > 0.0) reverb.process (l, r, numCh, oL, oR, p.revMix * revFade, p.revDuck);
            dryGain += 0.0015 * ((fxOnly && hfxOn ? 0.0 : 1.0) - dryGain);   // HARMONIC FX "MUTE LEAD": nur der Effekt
            oL *= dryGain; oR *= dryGain;
            if (hfxOn && p.spaceOn && p.chainOn) { double hl = 0, hr = 0; hfx.process (leadMono, sc != nullptr ? sc[i] : 0.0, hl, hr); oL += hl; oR += numCh > 1 ? hr : 0.0; if (numCh < 2) oL += hr; }

            outG += outC * (dbToGain (p.outputDb) - outG);     // OUTPUT: Summe vor dem Limiter
            oL *= outG; oR *= outG;
            limiter.process (oL, oR, numCh, p.limiter);
            ch[0][i] = (float) oL;
            if (numCh > 1) ch[1][i] = (float) oR;
            outPk = std::max (outPk, std::max (std::abs (oL), std::abs (oR)));
        }
        m.limitDb = (float) limiter.reductionDb();
        m.dlyLevel = (float) (dlyFade > 0 ? delay.wetLevel() : 0.0);
        m.dlyDuckDb = (float) (dlyFade > 0 ? delay.duckDb() : 0.0);
        m.revLevel = (float) (revFade > 0 ? reverb.wetLevel() : 0.0);
        m.revDuckDb = (float) (revFade > 0 ? reverb.duckDb() : 0.0);
        m.outPeak = (float) outPk;
        m.creative = creative.meters();
        m.creative.pitchFinished = creative.takePitchFinished();
        hasHarm = hL != nullptr;
        hfxTail = hfxAny ? (int) (7.0 * fs) : std::max (0, hfxTail - n);   // Ausklang nach dem Ausschalten
    }

private:
    double fs = 48000, fadeStep = 0.001, dlyFade = 0, revFade = 0, outC = 0.001, outG = 1.0;
    ChainParams target;
    CreativeRack creative;
    TempoDelay delay; FdnReverb reverb; OutputLimiter limiter;
    hfx::HarmonicFx hfx; bool hfxOn = false, hfxAny = false, fxOnly = false; int hfxTail = 0; double dryGain = 1.0;
    std::array<DelayLine, 2> harmDelay;
    bool hasHarm = false;
    double leadGain = 1.0;
};

} // namespace km
