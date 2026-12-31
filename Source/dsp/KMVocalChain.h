// KieseMusic Vocal Push – Signalkette v8 (v20.2: Konsonanten-Schutz, neuer DE-POP, Delta, Gain-Match)
//
// CORE (2x Oversampling):
//  IN ─┬─ [CLEAN UP: Rider ─ De-Ess ─ De-Harsh ─ De-Reverb] ─ PUSH (Up+Down, Lookahead) ─ GAIN
//      │   ─ [COLOR: TONE ─ BODY ─ SAT ─ LOFI ─ DOUBLER] ──────────────────────────────┐
//      └──────────────── Dry (latenzausgeglichen) ─────────────────────────── MIX ─────┘
// POST (Basis-Samplerate):
//  ─ CREATIVE (Layer) ─ [SPACE: Delay ┬ Reverb, Ducking] ─ Limiter ─ OUT
#pragma once
#include "KMDynamics.h"
#include "KMScope.h"
#include "KMManualEq.h"
#include "KMCompModes.h"
#include "KMVelvet.h"
#include "KMHarmonicFx.h"
#include "KMColor.h"
#include "KMBodyEngine.h"
#include "KMCreative.h"

namespace km
{

struct ChainParams
{
    float pushKnob = 0.5f;           // Stellung des PUSH-Reglers 0..1 (ohne PLUS-Aufschlag)
    float push = 0.5f, gainDb = 0.0f, tone = 0.0f, body = 0.0f, mix = 1.0f, outputDb = 0.0f;
    float lift = 0.0f, tame = 0.0f;
    bool  limiter = true, cleanOn = true, colorOn = true, spaceOn = true, satOn = true, lofiOn = false, dblOn = true;
    float deess = 0.0f, deharsh = 0.0f, dereverb = 0.0f, depop = 0.0f, breath = 0.0f, harshLo = 1000.0f, harshHi = 15000.0f;
    bool chainOn = true;
    bool  dDepop = false, dBreath = false, dDeess = false, dDereverb = false;
    bool  gapHold = true;   // Kompressor erholt sich nicht in Lücken (T/D/P, Atmer bleiben natürlich)   // Delta: nur das hören, was das Modul herausnimmt
    bool  compOn = true;  // false = Kompressor überbrücken (Harmonien haben eigene Kompression pro Stimme)
    int   compType = 0;   // 0 = PUSH, 1 = OPTO, 2 = VELVET (Auswahl-Reihenfolge im Plugin: VELVET, PUSH, OPTO)
    int   satType = 0;  float satAmt = 0.0f;
    int   lofiType = 0; float lofiAmt = 0.7f;   // lofiType: 0 = PHONE ... 4 = COMMS
    float width = 0.0f;
    bool  dlyOn = false; int dlyType = 0, dlyDiv = 3; float dlyFb = 0.35f, dlyMix = 0.25f, dlyDuck = 0.5f, dlyWidth = 1.0f;
    bool  revOn = false; int revType = 1;             float revSize = 0.5f, revMix = 0.2f, revDuck = 0.5f;
    CreativeParams creative;
    double bpm = 120.0;
    // MANUAL EQ
    bool eqOn = false, eqAuto = false; float eqOutDb = 0.0f; int eqSolo = -1; float eqSoloHz = 1000.0f, eqSoloQ = 1.0f;
    std::array<eq::BandParams, eq::kBands> eqBands {};
    bool eqResoOn = false; int eqResoMode = 2; float eqResoAmt = 0.7f;
    std::array<float, 6> eqRnF {}, eqRnG {}, eqRnQ {};
};

struct ChainMeters
{
    float grDownDb = 0, upDb = 0, netDb = 0, riderDb = 0, deessDb = 0, dereverbDb = 0, limitDb = 0;
    float satActivity = 0, lofiLevel = 0, dlyLevel = 0, dlyDuckDb = 0, revLevel = 0, revDuckDb = 0;
    float inPeak = 0, outPeak = 0, popDb = 0, clickAct = 0, breathDb = 0, breathK = 0;
    std::array<float, DeHarsh::kBands> harshCuts {}, harshLvl {};
    CreativeMeters creative;
};

//==============================================================================
// KONSONANTEN-SCHUTZ (v20.2): Der Kompressor regelt auf die Vokale; kurze Konsonanten rutschen sonst durch
// (P knallt) oder werden weggedrückt (T, Zischlaute). Hier bekommen Konsonanten das trockene Signal mal der
// Verstärkung, die der Kompressor gerade dem Vokal gibt – also dasselbe Verhältnis wie im Original.
// Erkennung auf dem unverzögerten Signal (= Vorschau um die Kompressor-Latenz), Anwendung auf das verzögerte.
class ConsonantGuard
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        vHp.highPass (fs, 200); vLp.lowPass (fs, 2500); hHp.highPass (fs, 3500); lLp.lowPass (fs, 150);
        oHp.highPass (fs, 200); oLp.lowPass (fs, 2500); dHp.highPass (fs, 200); dLp.lowPass (fs, 2500);
        for (int c = 0; c < 2; ++c) { pHp1[c].highPass (fs, 160); pHp2[c].highPass (fs, 160); }
        c2 = timeCoef (2.0, fs); c5 = timeCoef (5.0, fs); c40 = timeCoef (40.0, fs); cg = timeCoef (8.0, fs);
        cwA = timeCoef (1.0, fs); cwR = timeCoef (25.0, fs); pwR = timeCoef (30.0, fs);
        vDec = std::pow (10.0, -0.6 / fs);
        reset();
    }
    void reset()
    {
        vHp.reset(); vLp.reset(); hHp.reset(); lLp.reset(); oHp.reset(); oLp.reset(); dHp.reset(); dLp.reset();
        for (int c = 0; c < 2; ++c) { pHp1[c].reset(); pHp2[c].reset(); }
        eV = eH = eL = eF = eS = 0; cwE = pwE = 0; eo = ed = 0; g = 1.0; vRef = 1e-6;
    }
    // l/r: Eingang des Kompressors (unverzögert) · dl/dr: dasselbe Signal zeitgleich mit dem Kompressor-Ausgang · ol/orr: Kompressor-Ausgang (wird angepasst)
    inline void process (double l, double r, double dl, double dr, double& ol, double& orr, int numCh)
    {
        if (numCh < 2) { r = l; dr = dl; }
        // Erkennung (Vorschau)
        const double x = 0.5 * (l + r);
        const double xv = vLp.process (vHp.process (x, 0), 0), xh = hHp.process (x, 0), xl = lLp.process (x, 0);
        eV += c5 * (xv * xv - eV); eH += c2 * (xh * xh - eH); eL += c2 * (xl * xl - eL);
        eF += c2 * (x * x - eF); eS += c40 * (x * x - eS);
        const double hv = eH / (eV + 1e-12), lv = eL / (eV + 1e-12), tr = eF / (eS + 1e-12);
        const bool audible = eF > 1e-6;
        double c = 0.0, pp = 0.0;
        if (audible) c = std::clamp ((10.0 * std::log10 (hv + 1e-12) + 6.0) / 8.0, 0.0, 1.0);          // Zisch/T/K
        if (audible && tr > 8.0 && hv > 0.15) c = std::max (c, std::clamp ((tr - 8.0) / 8.0, 0.0, 1.0));    // Stoß
        if (audible && lv > 2.0 && tr > 4.0) pp = std::clamp ((lv - 2.0) / 3.0, 0.0, 1.0);                  // P/B
        c = std::max (c, pp);
        cwE += (c > cwE ? cwA : cwR) * (c - cwE);
        pwE += (pp > pwE ? cwA : pwR) * (pp - pwE);
        // Vokal-Verstärkung des Kompressors (nur nahe am Vokal-Spitzenpegel gemessen, an Konsonanten gehalten)
        const double dm = 0.5 * (dl + dr), om = 0.5 * (ol + orr);
        const double dv = dLp.process (dHp.process (dm, 0), 0), ov = oLp.process (oHp.process (om, 0), 0);
        ed += c5 * (dv * dv - ed); eo += c5 * (ov * ov - eo);
        if (ed > vRef) vRef = ed; else vRef *= vDec;
        if (cwE < 0.3 && ed > vRef * 0.01) { const double t = std::sqrt ((eo + 1e-14) / (ed + 1e-14)); g += cg * (std::clamp (t, 0.05, 30.0) - g); }
        if (cwE < 1e-4) return;
        auto fix = [&] (double d, double o, int ch)
        {
            const double hp = pHp2[ch].process (pHp1[ch].process (d, 0), 0);
            const double cons = (d + 0.75 * pwE * (hp - d)) * g;
            return o + cwE * (cons - o);
        };
        ol = fix (dl, ol, 0);
        orr = numCh > 1 ? fix (dr, orr, 1) : ol;
    }
private:
    double fs = 48000, c2 = 0, c5 = 0, c40 = 0, cg = 0, cwA = 0, cwR = 0, pwR = 0, vDec = 1;
    double eV = 0, eH = 0, eL = 0, eF = 0, eS = 0, cwE = 0, pwE = 0, eo = 0, ed = 0, g = 1, vRef = 1e-6;
    Biquad vHp, vLp, hHp, lLp, oHp, oLp, dHp, dLp, pHp1[2], pHp2[2];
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
        tone.prepare (fs); body.prepare (fs); bodyE.prepare (fs); sat.prepare (fs); lofi.prepare (fs); doubler.prepare (fs); manEq.prepare (fs); eqLat = 0; eqDecim = std::max (1, (int) std::lround (fs / 48000.0)); eqAccN = 0; eqAccPre = eqAccPost = 0.0;
        for (auto& d : dryDelay) d.prepare (latencySamples() + manEq.maxLatency() + 8);
        for (auto& d : riderBypass) d.prepare (cleanLatency() + 8);
        smoothC = timeCoef (20.0, fs);
        fadeStep = 1.0 / (0.02 * fs);
        lvlC = timeCoef (5000.0, fs); trimC = timeCoef (700.0, fs);
        levRmsC = timeCoef (25.0, fs); levRefC = timeCoef (4000.0, fs); levAtt = timeCoef (12.0, fs); levRel = timeCoef (300.0, fs);
        levHp.highPass (fs, 150.0); levLp.lowPass (fs, 2500.0);
        gmC = timeCoef (2000.0, fs);
        for (auto& d : popDeltaDly) d.prepare (rider.latencySamples() + 8);
        for (auto& d : deltaDly) d.prepare (compLatency() + manEq.maxLatency() + 8);
        cons.prepare (fs);
        fLen = scopeFrameLen (fs); fCount = 0;
        snap = true;
        reset();
    }
    void reset()
    {
        rider.reset(); dePop.reset(); breath.reset(); deEss.reset(); popDeEss.reset(); deHarsh.reset(); deReverb.reset(); comp.reset(); opto.prepare (fs); velvet.prepare (fs); for (auto& d : altDelay) d.reset(); for (auto& d : pushDelay) d.reset(); for (auto& d : velDelay) d.reset(); for (auto& d : bypDelay) d.reset(); tone.reset(); bodyE.reset(); manEq.reset();
        sat.reset(); lofi.reset(); doubler.reset();
        for (auto& d : dryDelay) d.reset();
        for (auto& d : riderBypass) d.reset();
        for (auto& d : popDeltaDly) d.reset();
        for (auto& d : deltaDly) d.reset();
        cons.reset(); gmPre = gmPost = 0.0; deltaK = 0.0; levInit = false; levRef = -30.0; levGr = 0.0; levG = 1.0; trimG = 1.0; levK = 0.0;
    }
    const ScopeRing& scope() const { return scopeRing; }
    // MANUAL EQ: Analyzer (nur befüllt, solange das EQ-Fenster offen ist)
    std::atomic<bool> eqView { false };
    SampleRing eqPre, eqPost;
    int eqLat = 0;                                            // aktuelle Vorschau des MANUAL EQ (Samples dieser Kette)
    int eqDecim = 1, eqAccN = 0; double eqAccPre = 0.0, eqAccPost = 0.0;
    const eq::ManualEq& manualEq() const { return manEq; }
    double chainRate() const { return fs / eqDecim; }      // Abtastrate der Analyzer-Ringe
    bool deltaActive() const { return deltaK > 0.0 || target.dDepop || target.dBreath || target.dDeess || target.dDereverb; }
    InputRider& inputRider() { return rider; }
    double extremeRef() const { return ratio0; }
    int cleanLatency() const { return rider.latencySamples() + dePop.latencySamples(); }
    int compLatency() const { return std::max (comp.latencySamples(), velvet.latencySamples()); }
    int latencySamples() const { return compLatency() + cleanLatency() + eqLat; }   // MANUAL EQ: Vorschau nur bei SPEKTRAL / FOLGEN
    void setParams (const ChainParams& p) { target = p; }

    void process (float* const* ch, int numCh, int n, ChainMeters& m)
    {
        numCh = std::min (numCh, 2);
        const auto& p = target;
        if (snap) { push = p.push; gainDb = p.gainDb; mix = p.mix; cleanK = p.cleanOn; colorK = p.colorOn; chainK = p.chainOn; compK = p.compOn ? 1.0 : 0.0; for (int t = 0; t < 3; ++t) typeW[t] = p.compType == t ? 1.0 : 0.0; snap = false; }
        tone.update (p.tone); body.update (std::min (0.0f, p.body)); bodyE.setAmount (std::max (0.0f, p.body)); lofi.setType (p.lofiOn ? p.lofiType + 1 : 0);
        for (int b = 0; b < eq::kBands; ++b) manEq.setBand (b, p.eqBands[(size_t) b]);
        manEq.setGlobal (p.eqOn, p.eqAuto, p.eqOutDb);
        manEq.setReso (p.eqResoOn, p.eqResoMode, p.eqResoAmt);
        for (int i = 0; i < 6; ++i) manEq.setFixed (i, p.eqRnG[(size_t) i] < -0.05f, p.eqRnF[(size_t) i], p.eqRnG[(size_t) i], std::max (2.0f, p.eqRnQ[(size_t) i]));
        manEq.endParams(); eqLat = manEq.latency();
        manEq.soloFreq = p.eqSoloHz; manEq.soloQ = p.eqSoloQ; manEq.setSolo (p.eqOn ? p.eqSolo : -1);
        const bool eqCapture = eqView.load (std::memory_order_relaxed);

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
            fIn = std::max (fIn, std::max (std::abs (l), std::abs (r)));
            const double dryL = l, dryR = r;

            // --- CLEAN UP
            {
                // Rider-Lookahead liegt immer im Pfad (konstante Latenz), auch wenn CLEAN UP aus ist
                double ul = l, ur = r;
                riderBypass[0].push (ul); riderBypass[1].push (ur);
                ul = riderBypass[0].readInt (cleanLatency()); ur = riderBypass[1].readInt (cleanLatency());
                double cl = l, cr = r;
                dePop.process (cl, cr, numCh, p.depop);          // Plosive & Klicks zuerst
                // Delta DE-POP: liegt vor dem Rider -> um dessen Vorschau verzögern
                popDeltaDly[0].push (p.dDepop ? dePop.delta (0) : 0.0); popDeltaDly[1].push (p.dDepop ? dePop.delta (1) : 0.0);
                double dlt0 = popDeltaDly[0].readInt (rider.latencySamples()), dlt1 = popDeltaDly[1].readInt (rider.latencySamples());
                if (rider.latencySamples() <= 0) { dlt0 = p.dDepop ? dePop.delta (0) : 0.0; dlt1 = p.dDepop ? dePop.delta (1) : 0.0; }
                rider.process (cl, cr, numCh, p.lift, p.tame);
                { const double a = cl, b = cr; breath.process (cl, cr, numCh, p.breath); if (p.dBreath) { dlt0 += a - cl; dlt1 += b - cr; } }
                { const double a = cl, b = cr; deEss.process (cl, cr, numCh, p.deess);   if (p.dDeess)  { dlt0 += a - cl; dlt1 += b - cr; } }
                deHarsh.setRange (p.harshLo, p.harshHi);
                deHarsh.process (cl, cr, numCh, p.deharsh);
                fDrIn = std::max (fDrIn, std::max (std::abs (cl), std::abs (cr)));
                deReverb.process (cl, cr, numCh, p.dereverb);
                fDrOut = std::max (fDrOut, std::max (std::abs (cl), std::abs (cr)));
                fPop = std::min (fPop, dePop.plosiveDb()); fClick = std::max (fClick, dePop.clickActivity());
                if (p.dDereverb) { dlt0 += deReverb.delta (0); dlt1 += deReverb.delta (1); }
                deltaDly[0].push (cleanK * dlt0); deltaDly[1].push (cleanK * (numCh > 1 ? dlt1 : dlt0));
                l = ul + cleanK * (cl - ul); r = ur + cleanK * (cr - ur);
            }

            // --- MANUAL EQ: vor dem Kompressor (formt, was der Kompressor hört), unabhängig vom COLOR-Schalter
            {
                const double pre = 0.5 * (l + (numCh > 1 ? r : l));
                if (manEq.active()) manEq.process (l, r, numCh);
                if (eqCapture)
                {   // Analyzer: auf ~48 kHz zurückgerechnet (Mittel über die Überabtastung) – feine Auflösung im Bass
                    eqAccPre += pre; eqAccPost += 0.5 * (l + (numCh > 1 ? r : l));
                    if (++eqAccN >= eqDecim) { eqPre.push ((float) (eqAccPre / eqDecim)); eqPost.push ((float) (eqAccPost / eqDecim)); eqAccPre = eqAccPost = 0.0; eqAccN = 0; }
                }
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
                comp.gapHold = p.gapHold; opto.gapHold = p.gapHold;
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
                // GAIN-MATCH für EXTREME: gleiche Lautheit wie bei 100 % (Vergleich direkt vor/nach der Nivellierstufe)
                {
                    // Nivellierer und Lautheitsabgleich rechnen IMMER mit – ohne PLUS so, als wäre PLUS an (mit der jetzigen Knopf-Stellung).
                    // Beim Einschalten ist alles schon eingeschwungen: kein Lautstärke-Loch, sofort der volle Effekt (nur 30 ms Überblendung).
                    const double pre2 = outL * outL + outR * outR;
                    const double exUse = std::max (ex, (double) p.pushKnob);
                    levelerTrack (outL, outR, exUse);
                    const double gAct = levG * trimG, post2 = pre2 * gAct * gAct;
                    if (l * l + r * r > 2.0e-5) { gmPre += gmC * (pre2 - gmPre); gmPost += gmC * (post2 - gmPost); }
                    // Regelschleife: Lautheit nach dem Abgleich = Lautheit ohne Nivellierer (= bei 100 %)
                    if (gmPost > 1.0e-12) trimG = std::clamp (trimG + trimC * trimG * (std::sqrt (gmPre / gmPost) - 1.0), 1.0, 10.0);
                    levK = std::clamp (levK + (ex > 0.0 ? fadeStep : -fadeStep), 0.0, 1.0);
                    const double gOut = 1.0 + levK * (gAct - 1.0);
                    outL *= gOut; outR *= gOut;
                }
                // Überbrücken (gleiche Laufzeit): verzögertes Eingangssignal statt Kompressor
                bypDelay[0].push (l); bypDelay[1].push (r);
                compK = std::clamp (compK + (p.compOn ? fadeStep : -fadeStep), 0.0, 1.0);
                const double bl = bypDelay[0].readInt (cl), br = bypDelay[1].readInt (cl);
                // KONSONANTEN-SCHUTZ: an Konsonanten bekommt die Stimme die Verstärkung des umgebenden Vokals
                // (natürliches Verhältnis wie im Original), P/B-Stöße dabei sanft entschärft
                cons.process (l, r, bl, br, outL, outR, numCh);
                l = bl + compK * (outL - bl); r = br + compK * (outR - br);
            }
            const double g = dbToGain (gainDb);

            // --- COLOR
            if (colorK > 0.0)
            {
                double cl = tone.process (l, 0), cr = numCh > 1 ? tone.process (r, 1) : cl;
                // BODY: minus = alter Entdröhner, plus = Stimm-Engine (folgt dem Grundton, LOW END+ bis 200 %)
                if (p.body > 0.0005f) { bodyE.analyse (0.5 * (cl + cr)); cl = bodyE.process (cl, 0); if (numCh > 1) cr = bodyE.process (cr, 1); else cr = cl; }
                else { cl = body.process (cl, 0); if (numCh > 1) cr = body.process (cr, 1); else cr = cl; }
                const float sa = p.satOn ? p.satAmt : 0.0f;
                fSat = std::max (fSat, std::max (std::abs (cl), std::abs (cr)));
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
            // DELTA: statt der Kette nur das, was die gewählten CLEAN-UP-Module herausnehmen (zeitrichtig)
            {
                const bool dOn = p.dDepop || p.dBreath || p.dDeess || p.dDereverb;
                deltaK = std::clamp (deltaK + (dOn ? fadeStep : -fadeStep), 0.0, 1.0);
                const double xl = deltaDly[0].readInt (compLatency() + eqLat), xr = deltaDly[1].readInt (compLatency() + eqLat);
                if (deltaK > 0.0) { l += deltaK * (xl - l); r += deltaK * (xr - r); }
            }

            ch[0][i] = (float) l;
            if (numCh > 1) ch[1][i] = (float) r;
            if (++fCount >= fLen) emitFrame();
        }

        if (p.compType == 2)      { const double vg = velvet.lastGain(); m.grDownDb = (float) std::max (0.0, -vg); m.upDb = (float) std::max (0.0, vg); m.netDb = (float) vg; }
        else if (p.compType == 1) { m.grDownDb = (float) opto.reductionDb();  m.upDb = 0.0f; m.netDb = (float) opto.gainDb(); }
        else { m.grDownDb = (float) comp.downDb(); m.upDb = (float) comp.upDb(); m.netDb = (float) comp.netDb(); }
        m.riderDb = (float) rider.currentDb(); m.deessDb = (float) deEss.reductionDb(); m.popDb = (float) dePop.plosiveDb(); m.clickAct = (float) dePop.clickActivity();
        m.breathDb = (float) breath.gainDb(); m.breathK = (float) breath.breathiness(); m.dereverbDb = (float) deReverb.reductionDb();
        m.satActivity = (float) sat.activity(); m.lofiLevel = (float) lofi.level();
        m.inPeak = (float) inPk;
        const auto& c = deHarsh.cuts();
        for (size_t b = 0; b < c.size(); ++b) { m.harshCuts[b] = (float) c[b]; m.harshLvl[b] = (float) deHarsh.levelDb ((int) b); }
    }

private:
    double fs = 48000, smoothC = 0.001, fadeStep = 0.001, push = 0.5, gainDb = 0, mix = 1, cleanK = 1, colorK = 1, chainK = 1;
    bool snap = true;
    ChainParams target;
    InputRider rider; DePop dePop; BreathControl breath; DeEsser deEss, popDeEss; DeHarsh deHarsh; DeReverb deReverb; PushCompressor comp; comp::Opto opto; Velvet velvet;
    std::array<DelayLine, 2> pushDelay, velDelay, bypDelay, popDeltaDly, deltaDly; double compK = 1.0, deltaK = 0.0, gmPre = 0.0, gmPost = 0.0, gmC = 0.0;
    ConsonantGuard cons;
    static constexpr double kRatio0[3] = { 3.5, 8.9, 2.0 };   // typischer Pegel 100 % / Eingang je Kompressor (falls direkt mit EXTREME gestartet)
    // Nivellierstufe für EXTREME: RMS im Vokalbereich (150 Hz – 2,5 kHz), weiche Kennlinie, langsames Release
    double levPw = 1.0e-9, levRef = -30.0, levGr = 0.0, levG = 1.0, inLvl = 0.0, preLvl = 0.0, ratio0 = -1.0, trimG = 1.0, lvlC = 0.0, trimC = 0.0;
    double levK = 0.0, levRmsC = 0.0, levRefC = 0.0, levAtt = 0.0, levRel = 0.0; bool levInit = false;
    Biquad levHp, levLp;
    void levelerTrack (double l, double r, double ex)       // misst und rechnet die Absenkung, verändert das Signal nicht
    {
        const double m = 0.5 * (l + r);
        const double sc = levLp.process (levHp.process (m, 0), 0);
        levPw += levRmsC * (sc * sc - levPw);
        const double x = 10.0 * std::log10 (levPw + 1.0e-12) + 3.0;
        if (x > -50.0) { if (! levInit) { levRef = x; levInit = true; } levRef += levRefC * (x - levRef); }   // typischer Pegel beim Singen (einige Sekunden)
        const double T = levRef - 1.0 - 7.0 * ex, R = 1.0 + 5.0 * ex, W = 10.0, d = x - T;
        double gr = 0.0;
        if (2.0 * d > W) gr = d - d / R;
        else if (2.0 * d > -W) gr = (1.0 - 1.0 / R) * (d + 0.5 * W) * (d + 0.5 * W) / (2.0 * W);
        // Konsonanten und Pausen (wenig Vokal-Energie): Verstärkung einfrieren, sonst springt der nächste Vokal hoch
        if (x > levRef - 6.0) levGr += (gr > levGr ? levAtt : levRel) * (gr - levGr);
        levG = dbToGain (-levGr);
    }
    std::array<DelayLine, 2> altDelay; double typeW[3] = { 1.0, 0.0, 0.0 };
    ToneShaper tone; BodyShelf body; BodyEngine bodyE; Saturator sat; Lofi lofi; Doubler doubler;
    std::array<DelayLine, 2> dryDelay, riderBypass;

    eq::ManualEq manEq;
    // Messverlauf für die Grafiken (alle ~5 ms ein Punkt)
    ScopeRing scopeRing;
    int fLen = 240, fCount = 0;
    double fIn = 0, fDrIn = 0, fDrOut = 0, fPop = 0, fClick = 0, fSat = 0;
    void emitFrame()
    {
        ScopeFrame f;
        f.inDb = toDbF (fIn);
        f.riderLvl = (float) rider.levelDb(); f.riderRef = (float) rider.referenceDb(); f.riderGain = (float) rider.currentDb();
        f.sibDb = (float) deEss.sibilanceDb(); f.sibThr = (float) DeEsser::thresholdDb (target.deess); f.deessGr = (float) deEss.reductionDb();
        f.breathK = (float) breath.breathiness(); f.breathGr = (float) breath.gainDb();
        f.popGr = (float) fPop; f.click = (float) fClick;
        f.drIn = toDbF (fDrIn); f.drOut = toDbF (fDrOut); f.drRed = (float) deReverb.reductionDb();
        f.satIn = (float) fSat; f.lofiOut = (float) lofi.level();
        scopeRing.push (f);
        fCount = 0; fIn = fDrIn = fDrOut = fSat = 0; fPop = 0; fClick = 0;
    }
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
        fLen = scopeFrameLen (fs); fCount = 0;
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
    const ScopeRing& scope() const { return scopeRing; }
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
            fFx = std::max (fFx, std::max (std::abs (l), std::abs (r)));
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
            if (++fCount >= fLen)
            {
                ScopeFrame f;
                f.fxIn = toDbF (fFx);
                f.dlyWet = dlyFade > 0 ? toDbF (delay.wetLevel() * 2.0) : -100.0f; f.dlyDuck = dlyFade > 0 ? (float) delay.duckDb() : 0.0f;
                f.revWet = revFade > 0 ? toDbF (reverb.wetLevel() * 2.0) : -100.0f; f.revDuck = revFade > 0 ? (float) reverb.duckDb() : 0.0f;
                { const auto cm = creative.meters(); for (size_t c = 0; c < cm.level.size() && c < f.cre.size(); ++c) f.cre[c] = toDbF (cm.level[c] * 1.4); }
                scopeRing.push (f);
                fCount = 0; fFx = 0;
            }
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
    ScopeRing scopeRing; int fLen = 240, fCount = 0; double fFx = 0;   // Messverlauf Delay/Hall
};

} // namespace km
