// KieseMusic Vocal Mix Designer – MANUAL EQ Fenster
// Großer Analyzer-EQ: Punkte ziehen (Frequenz/Gain), Mausrad = Q, Doppelklick = neues Band / Band löschen,
// Alt + Ziehen = Band vorhören, Rechtsklick = Typ und Steilheit, Entf = Band löschen, Strg/Cmd-Klick = Gain auf 0.
// "S" über jedem Punkt = Band solo. RESONANZEN (FEST / DYNAMISCH / FOLGEN) und LEARN (EQ-Vorschlag) in der Leiste oben.
#pragma once
#include <JuceHeader.h>
#include "KMGui.h"
#include "PluginProcessor.h"
#include "dsp/KMManualEq.h"
#include "dsp/KMEqLearn.h"

namespace kmeq
{
using namespace juce;
using namespace kmui;
namespace keq = km::eq;
using kmlang::tr;

inline Colour bandColour (int i)
{
    static const uint32 c[keq::kBands] = { 0xffffb435, 0xffea7321, 0xffe5484d, 0xffe86bb0, 0xff9b7bff, 0xff4ea4ff, 0xff38d4c0, 0xff8fd14f };
    return Colour (c[jlimit (0, keq::kBands - 1, i)]);
}
inline const StringArray& typeNames()
{
    static const StringArray t { "BELL", "LOW SHELF", "HIGH SHELF", "LOW CUT", "HIGH CUT", "NOTCH", "TILT" };
    return t;
}
inline const Colour resoColour { 0xff4fe3c1 };      // RESONANZEN (Kerben)
inline double peakDb (double f, double fc, double q, double g, double fsr)        // RBJ-Glocke, Betrag in dB
{
    if (std::abs (g) < 0.01) return 0.0;
    const double A = std::pow (10.0, g / 40.0), w0 = 2 * MathConstants<double>::pi * fc / fsr, al = std::sin (w0) / (2 * q), c = std::cos (w0);
    const double b0 = 1 + al * A, b1 = -2 * c, b2 = 1 - al * A, a0 = 1 + al / A, a1 = -2 * c, a2 = 1 - al / A;
    const std::complex<double> z = std::polar (1.0, -2 * MathConstants<double>::pi * f / fsr), z2 = z * z;
    return 20.0 * std::log10 (std::abs ((b0 + b1 * z + b2 * z2) / (a0 + a1 * z + a2 * z2)) + 1e-12);
}
inline String hzText (double f) { return f >= 1000.0 ? String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz" : String (roundToInt (f)) + " Hz"; }

//==============================================================================
// Die große Anzeige mit Kurve, Punkten und Analyzer
class EqGraph : public Component, private Timer
{
public:
    EqGraph (KMVocalPushProcessor& p) : proc (p)
    {
        setWantsKeyboardFocus (true);
        fft = std::make_unique<dsp::FFT> (kOrder);
        win.resize ((size_t) kN); for (int i = 0; i < kN; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (kN - 1));
        work.resize ((size_t) kN * 2);
        specPre.fill (-120.0f); specPost.fill (-120.0f);
        startTimerHz (30);
    }
    std::function<void (int)> onSelect;          // Band ausgewählt (für die Leiste unten)
    std::vector<keq::BandParams> suggest; bool showSuggest = false;      // LEARN: vorgeschlagene Kurve (gestrichelt)
    String statusText;                                                   // oben links im Feld (Lernen …)
    Rectangle<float> suggestBox;                                         // Hintergrund der LEARN-Leiste (oben rechts im Feld)
    // ----- RESONANZEN
    float rn (int i, const char* k) const { return proc.apvts.getRawParameterValue (pid::eqRn (i, k))->load(); }
    bool resoOn() const { return proc.apvts.getRawParameterValue (pid::eqResoOn)->load() > 0.5f; }
    int resoMode() const { return (int) proc.apvts.getRawParameterValue (pid::eqResoMode)->load(); }
    double resoScale() const { return 0.35 + 0.95 * proc.apvts.getRawParameterValue (pid::eqResoAmt)->load() / 100.0; }
    double resoDepthShown (int i) const { return resoMode() == 1 ? (double) proc.eqLook().liveFixedDb[(size_t) i].load() : jmax (-15.0, rn (i, "G") * resoScale()); }
    Point<float> resoPos (int i) const { return { xOf (rn (i, "F")), yOf (jmax (-15.0, rn (i, "G") * resoScale())) }; }
    int resoAt (Point<float> pt) const
    {
        if (! resoOn() || resoMode() == 2) return -1;
        for (int i = 0; i < 6; ++i) if (rn (i, "G") < -0.05f && resoPos (i).getDistanceFrom (pt) < 10.0f) return i;
        return -1;
    }
    // ----- SOLO-Knopf über jedem benutzten Punkt
    Rectangle<float> soloRect (int b) const
    {
        const auto c = nodePos (b); float y = c.y - 24.0f; if (y - 8 < plot().getY() + 2) y = c.y + 24.0f;
        return Rectangle<float> (17.0f, 15.0f).withCentre ({ c.x, y });
    }
    int soloAt (Point<float> pt) const
    {
        for (int b = 0; b < keq::kBands; ++b) { const auto p = bandParams (b); if (p.on && soloRect (b).expanded (2.0f).contains (pt)) return b; }
        return -1;
    }
    std::function<void()> onSoloChanged;
    int selected = -1;
    int analyzerMode = 2;                        // 0 aus, 1 vorher, 2 nachher, 3 beides
    float range = 18.0f;                         // ± dB der Anzeige

    // ----- Parameter -----
    RangedAudioParameter* par (int b, const char* k) const { return proc.apvts.getParameter (pid::eqB (b, k)); }
    float val (int b, const char* k) const { return proc.apvts.getRawParameterValue (pid::eqB (b, k))->load(); }
    void setVal (int b, const char* k, float v) { if (auto* p = par (b, k)) p->setValueNotifyingHost (p->convertTo0to1 (v)); }
    keq::BandParams bandParams (int b) const
    {
        keq::BandParams p; p.on = val (b, "On") > 0.5f; p.type = (int) val (b, "Type"); p.freq = val (b, "Freq"); p.gainDb = val (b, "Gain");
        p.q = val (b, "Q"); p.slope = (int) val (b, "Slope"); p.dynRange = val (b, "DynR"); p.dynThr = val (b, "DynT"); p.mode = (int) val (b, "Mode"); return p;
    }

    // ----- Koordinaten -----
    Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (1.0f).withTrimmedBottom (16.0f).withTrimmedRight (30.0f); }
    float xOf (double f) const { auto r = plot(); return r.getX() + (float) (std::log (f / 20.0) / std::log (1000.0)) * r.getWidth(); }
    double fOf (float x) const { auto r = plot(); return 20.0 * std::pow (1000.0, jlimit (0.0, 1.0, (double) ((x - r.getX()) / r.getWidth()))); }
    float yOf (double db) const { auto r = plot(); return r.getCentreY() - (float) (db / range) * r.getHeight() * 0.46f; }
    double dbOf (float y) const { auto r = plot(); return (r.getCentreY() - y) / (r.getHeight() * 0.46f) * range; }
    // Kuhschwänze und Tilt: Punkt sitzt auf der Kurve (halbe Verstärkung an der Eckfrequenz)
    static double nodeScale (int t) { return (t == keq::LowShelf || t == keq::HighShelf || t == keq::Tilt) ? 0.5 : 1.0; }
    Point<float> nodePos (int b) const
    {
        const auto p = bandParams (b);
        const bool g = keq::Band::hasGain (p.type);
        return { xOf (p.freq), g ? yOf (p.gainDb * nodeScale (p.type)) : yOf (0.0) };
    }

    void paint (Graphics& g) override
    {
        auto r = plot();
        drawScreen (g, getLocalBounds().toFloat(), 12.0f);
        // Raster: Frequenzen
        for (double f : { 20.0, 30.0, 40.0, 50.0, 60.0, 70.0, 80.0, 90.0, 100.0, 200.0, 300.0, 400.0, 500.0, 600.0, 700.0, 800.0, 900.0, 1000.0,
                          2000.0, 3000.0, 4000.0, 5000.0, 6000.0, 7000.0, 8000.0, 9000.0, 10000.0, 20000.0 })
        {
            const bool major = f == 100.0 || f == 1000.0 || f == 10000.0;
            g.setColour (Colours::white.withAlpha (major ? 0.09f : 0.035f)); g.fillRect (std::round (xOf (f)), r.getY(), 1.0f, r.getHeight());
        }
        g.setFont (font (9.0f, false));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            g.setColour (col::sDim); const float x = xOf (f);
            g.drawText (f >= 1000.0 ? String ((int) (f / 1000.0)) + "k" : String ((int) f), Rectangle<float> (x - 18, r.getBottom() + 2, 36, 12),
                        f <= 20.0 ? Justification::centredLeft : (f >= 20000.0 ? Justification::centredRight : Justification::centred));
        }
        // Raster: dB
        const float step = range <= 6.0f ? 2.0f : (range <= 12.0f ? 3.0f : (range <= 18.0f ? 6.0f : 10.0f));
        for (float d = -range; d <= range + 0.01f; d += step)
        {
            const float y = std::round (yOf (d));
            g.setColour (Colours::white.withAlpha (std::abs (d) < 0.01f ? 0.14f : 0.05f)); g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
            g.setColour (col::sDim); g.drawText ((d > 0 ? "+" : "") + String ((int) d), Rectangle<float> (r.getRight() + 2, y - 6, 28, 12), Justification::centredLeft);
        }
        // Analyzer
        if (analyzerMode > 0) drawAnalyzer (g, r);
        // Kurven
        const double fsr = proc.eqRate();
        const int n = (int) r.getWidth();
        std::array<std::array<keq::Bq, 8>, keq::kBands> secs; std::array<int, keq::kBands> ns {}; std::array<bool, keq::kBands> onB {};
        std::array<keq::BandParams, keq::kBands> bp {}; bool anySpec = false;
        for (int b = 0; b < keq::kBands; ++b)
        {
            const auto p = bandParams (b); onB[(size_t) b] = p.on; bp[(size_t) b] = p;
            // DYNAMISCH: die Kurve zeigt das Band so, wie es gerade wirkt (bewegt sich in Echtzeit)
            const double gNow = p.gainDb + (p.mode == 1 && keq::Band::hasGain (p.type) ? (double) proc.manualEqDynamicDb (b) : 0.0);
            if (p.on) keq::designBand (p, fsr, gNow, 1.0, secs[(size_t) b], ns[(size_t) b]);
            anySpec |= p.on && p.mode == 2;
        }
        const auto& look = proc.eqLook();
        const bool eqOn = proc.apvts.getRawParameterValue (pid::eqOn)->load() > 0.5f;
        const double outDb = proc.apvts.getRawParameterValue (pid::eqOut)->load();
        // RESONANZEN in der Gesamtkurve: feste Kerben (FEST: Tiefe, DYNAMISCH: gerade jetzt), FOLGEN: wo sie gerade sitzen
        struct Nt { double f, q, g; }; std::vector<Nt> notches;
        if (resoOn())
        {
            if (resoMode() == 2) for (auto& lf : proc.eqLook().liveFollow) { const double f = lf.f.load(), d = lf.d.load(); if (f > 20.0 && d < -0.1) notches.push_back ({ f, 14.0, d }); }
            else for (int i = 0; i < 6; ++i) if (rn (i, "G") < -0.05f) notches.push_back ({ rn (i, "F"), rn (i, "Q"), resoDepthShown (i) });
        }
        Path total; Path selArea; Path sugg;
        for (int i = 0; i <= n; ++i)
        {
            const float x = r.getX() + (float) i;
            const double f = fOf (x), w = 2.0 * MathConstants<double>::pi * f / fsr;
            double db = outDb;
            for (int b = 0; b < keq::kBands; ++b)
                if (onB[(size_t) b])
                {
                    std::complex<double> h = 1.0; for (int s = 0; s < ns[(size_t) b]; ++s) h *= secs[(size_t) b][(size_t) s].response (w);
                    double bd = 20.0 * std::log10 (std::abs (h) + 1e-12);
                    db += bd;
                    if (b == selected && bp[(size_t) b].mode == 2) bd += look.curveAt (f) * km::eq::spectralWeight (bp[(size_t) b].type, bp[(size_t) b].freq, bp[(size_t) b].q, f);
                    if (b == selected) { const float y = yOf (jlimit (-range * 1.2, range * 1.2, bd)); if (i == 0) selArea.startNewSubPath (x, yOf (0)); selArea.lineTo (x, y); }
                }
            for (auto& nt : notches) db += peakDb (f, nt.f, nt.q, nt.g, fsr);
            if (anySpec) db += look.curveAt (f);                // SPEKTRAL: jede einzelne Absenkung, so fein wie berechnet
            const float y = yOf (jlimit (-range * 1.15, range * 1.15, db));
            if (i == 0) total.startNewSubPath (x, y); else total.lineTo (x, y);
            if (showSuggest && (i % 2 == 0 || i == n))
            {
                double sd = 0;
                for (auto& sp : suggest) { std::array<keq::Bq, 8> sc; int nsc = 1; keq::designBand (sp, fsr, sp.gainDb, 1.0, sc, nsc);
                                           std::complex<double> h = 1.0; for (int k = 0; k < nsc; ++k) h *= sc[(size_t) k].response (w); sd += 20.0 * std::log10 (std::abs (h) + 1e-12); }
                const float ys = yOf (jlimit (-range * 1.15, range * 1.15, sd));
                if (sugg.isEmpty()) sugg.startNewSubPath (x, ys); else sugg.lineTo (x, ys);
            }
        }
        if (selected >= 0 && onB[(size_t) selected] && ! selArea.isEmpty())
        {
            selArea.lineTo (r.getRight(), yOf (0)); selArea.closeSubPath();
            g.setColour (bandColour (selected).withAlpha (0.16f)); g.fillPath (selArea);
        }
        Path fill (total); fill.lineTo (r.getRight(), yOf (0)); fill.lineTo (r.getX(), yOf (0)); fill.closeSubPath();
        g.setGradientFill (ColourGradient (col::gold.withAlpha (0.06f), r.getX(), 0, col::red.withAlpha (0.06f), r.getRight(), 0, false)); g.fillPath (fill);
        const float alpha = eqOn ? 1.0f : 0.35f;
        g.setColour (col::orange.withAlpha (0.22f * alpha)); g.strokePath (total, PathStrokeType (6.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setGradientFill (brandGradient (r.getX(), 0, r.getRight(), 0, alpha)); g.strokePath (total, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        if (showSuggest && ! sugg.isEmpty())
        {   // LEARN-Vorschlag: gestrichelt
            Path dashed; const float dl[] = { 7.0f, 5.0f }; PathStrokeType (2.0f).createDashedStroke (dashed, sugg, dl, 2);
            g.setColour (Colours::white.withAlpha (0.85f)); g.fillPath (dashed);
        }
        // RESONANZEN: Punkte
        if (resoOn())
        {
            if (resoMode() == 2)
                for (auto& lf : proc.eqLook().liveFollow)
                {
                    const float f = lf.f.load(), d = lf.d.load(); if (f < 20.0f || d > -0.3f) continue;
                    const float x = xOf (f), y = yOf (jmax ((double) -range, (double) d));
                    g.setColour (resoColour.withAlpha (0.35f)); g.fillRect (x - 0.5f, yOf (0), 1.0f, y - yOf (0));
                    g.setColour (resoColour); g.fillEllipse (x - 4.5f, y - 4.5f, 9.0f, 9.0f);
                }
            else
                for (int i = 0; i < 6; ++i)
                {
                    if (rn (i, "G") >= -0.05f) continue;
                    const auto c = resoPos (i); const float yl = yOf (jmax ((double) -range, resoDepthShown (i)));
                    Path d; d.addPolygon (c, 4, 6.5f, MathConstants<float>::pi * 0.25f);
                    g.setColour (resoColour.withAlpha (i == dragReso || i == hoverReso ? 1.0f : 0.85f)); g.fillPath (d);
                    if (resoMode() == 1) { g.setColour (resoColour); g.fillRect (c.x - 6.0f, yl - 1.0f, 12.0f, 2.0f); }
                }
        }

        // Punkte
        for (int b = 0; b < keq::kBands; ++b)
        {
            const auto p = bandParams (b);
            const bool used = p.on || b == selected || std::abs (p.gainDb) > 0.01f;
            if (! used) continue;
            const auto c = nodePos (b); const Colour bc = bandColour (b);
            // dynamisch: Bereich als Balken, aktuelle Zusatz-Verstärkung als Strich
            const float rad = b == selected ? 9.0f : 7.5f;
            if (b == selected) { g.setColour (bc.withAlpha (0.25f)); g.fillEllipse (c.x - rad - 5, c.y - rad - 5, (rad + 5) * 2, (rad + 5) * 2); }
            if (p.on) { g.setColour (bc); g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2); }
            else      { g.setColour (Colour (0xff07080b)); g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2); g.setColour (bc.withAlpha (0.7f)); g.drawEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2, 1.5f); }
            if (b == selected) { g.setColour (Colours::white); g.drawEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2, 1.5f); }
            g.setColour (p.on ? Colour (0xff120a04) : bc); g.setFont (font (9.5f, true));
            g.drawText (String (b + 1), Rectangle<float> (c.x - rad, c.y - rad, rad * 2, rad * 2), Justification::centred);
        }
        // SOLO-Knöpfe über den Punkten
        for (int b = 0; b < keq::kBands; ++b)
        {
            const auto p = bandParams (b); if (! p.on) continue;
            const auto sr = soloRect (b); const bool on = soloLatched && selected == b;
            g.setColour (on ? col::gold : Colour (0xe0101217)); g.fillRoundedRectangle (sr, 4.0f);
            g.setColour (on ? col::gold : bandColour (b).withAlpha (hoverSolo == b ? 1.0f : 0.6f)); g.drawRoundedRectangle (sr, 4.0f, 1.0f);
            g.setColour (on ? Colour (0xff120a04) : Colours::white.withAlpha (hoverSolo == b ? 1.0f : 0.75f)); g.setFont (font (9.0f, true));
            g.drawText ("S", sr, Justification::centred);
        }
        if (! suggestBox.isEmpty())
        {
            g.setColour (Colour (0xf0101217)); g.fillRoundedRectangle (suggestBox, 9.0f);
            g.setColour (resoColour.withAlpha (0.7f)); g.drawRoundedRectangle (suggestBox, 9.0f, 1.0f);
            g.setColour (col::sDim); g.setFont (font (10.0f, true));
            g.drawText (tr ("SUGGESTION", "VORSCHLAG"), suggestBox.withWidth (92.0f).reduced (10.0f, 0.0f), Justification::centredLeft);
        }
        if (statusText.isNotEmpty())
        {
            g.setFont (font (10.5f, true)); const float w = GlyphArrangement::getStringWidth (font (10.5f, true), statusText) + 18.0f;
            auto box = Rectangle<float> (r.getX() + 8, r.getY() + 8, w, 22.0f);
            g.setColour (Colour (0xe0101217)); g.fillRoundedRectangle (box, 7.0f);
            g.setColour (resoColour.withAlpha (0.8f)); g.drawRoundedRectangle (box, 7.0f, 1.0f);
            g.setColour (col::sText); g.drawText (statusText, box, Justification::centred);
        }
        // Info zum Punkt unter der Maus / beim Ziehen
        const int info = dragBand >= 0 ? dragBand : hoverBand;
        if (info >= 0)
        {
            const auto p = bandParams (info); const auto c = nodePos (info);
            String s = typeNames()[p.type] + "   " + hzText (p.freq);
            if (keq::Band::hasGain (p.type)) s << "   " << (p.gainDb > 0 ? "+" : "") << String (p.gainDb, 1) << " dB";
            if (p.type == keq::LowCut || p.type == keq::HighCut) s << "   " << keq::kSlopes[jlimit (0, keq::kSlopeCount - 1, p.slope)] << " dB/oct";
            else if (p.type != keq::Tilt) s << "   Q " << String (p.q, 2);
            if (soloBand == info) s << "   " << tr ("(LISTEN)", "(VORHÖREN)");
            const float w = GlyphArrangement::getStringWidth (font (10.0f, true), s) + 16.0f;
            auto box = Rectangle<float> (c.x - w * 0.5f, c.y - 36.0f, w, 20.0f);
            if (box.getY() < r.getY() + 2) box.setY (c.y + 16.0f);
            box.setX (jlimit (r.getX() + 2, r.getRight() - w - 2, box.getX()));
            g.setColour (Colour (0xf0101217)); g.fillRoundedRectangle (box, 6.0f);
            g.setColour (bandColour (info).withAlpha (0.8f)); g.drawRoundedRectangle (box, 6.0f, 1.0f);
            g.setColour (col::sText); g.setFont (font (10.0f, true)); g.drawText (s, box, Justification::centred);
        }
        if (const int ri = dragReso >= 0 ? dragReso : hoverReso; ri >= 0)
        {
            const auto c = resoPos (ri);
            const String t = tr ("RESONANCE  ", "RESONANZ  ") + hzText (rn (ri, "F")) + "   " + String (resoDepthShown (ri), 1) + " dB" + tr ("   (double-click = delete)", "   (Doppelklick = löschen)");
            const float w = GlyphArrangement::getStringWidth (font (10.0f, true), t) + 16.0f;
            auto box = Rectangle<float> (jlimit (r.getX() + 2, r.getRight() - w - 2, c.x - w * 0.5f), c.y + 14.0f, w, 20.0f);
            g.setColour (Colour (0xf0101217)); g.fillRoundedRectangle (box, 6.0f); g.setColour (resoColour); g.drawRoundedRectangle (box, 6.0f, 1.0f);
            g.setColour (col::sText); g.setFont (font (10.0f, true)); g.drawText (t, box, Justification::centred);
        }
        // Hinweis, solange noch kein Band benutzt wird
        bool any = false; for (int b = 0; b < keq::kBands; ++b) any |= onB[(size_t) b];
        if (! any)
        {
            g.setColour (col::sDim); g.setFont (font (11.0f, false));
            g.drawText (tr ("Double-click to add a band  ·  drag = frequency / gain  ·  mouse wheel = Q  ·  Alt + drag = listen  ·  right-click = type",
                            "Doppelklick: neues Band  ·  Ziehen = Frequenz / Gain  ·  Mausrad = Q  ·  Alt + Ziehen = vorhören  ·  Rechtsklick = Typ"),
                        r.withTrimmedTop (r.getHeight() * 0.62f).withHeight (20.0f), Justification::centred);
        }
    }

    // ----- Maus -----
    int bandAt (Point<float> pt) const
    {
        int best = -1; float bd = 14.0f;
        for (int b = 0; b < keq::kBands; ++b)
        {
            const auto p = bandParams (b);
            if (! (p.on || b == selected)) continue;
            const float d = nodePos (b).getDistanceFrom (pt);
            if (d < bd) { bd = d; best = b; }
        }
        return best;
    }
    void select (int b) { selected = b; if (onSelect) onSelect (b); repaint(); }

    void mouseMove (const MouseEvent& e) override
    {
        const int h = bandAt (e.position), so = soloAt (e.position), ro = resoAt (e.position);
        if (h != hoverBand || so != hoverSolo || ro != hoverReso) { hoverBand = h; hoverSolo = so; hoverReso = ro; repaint(); }
    }
    void mouseExit (const MouseEvent&) override { hoverBand = hoverSolo = hoverReso = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (const int sb = soloAt (e.position); sb >= 0 && ! e.mods.isPopupMenu())
        {   // SOLO über dem Punkt: an/aus (folgt dem Band)
            const bool was = soloLatched && selected == sb;
            select (sb); setSoloLatched (! was); if (onSoloChanged) onSoloChanged(); return;
        }
        if (const int ri = resoAt (e.position); ri >= 0)
        {
            dragReso = ri; startF = rn (ri, "F"); startG = rn (ri, "G"); startPos = e.position;
            for (auto* k : { "F", "G" }) if (auto* p = proc.apvts.getParameter (pid::eqRn (ri, k))) p->beginChangeGesture();
            return;
        }
        const int b = bandAt (e.position);
        if (e.mods.isPopupMenu()) { if (b >= 0) { select (b); showMenu (b); } return; }
        if (b < 0) return;
        select (b);
        if (e.mods.isCommandDown()) { gesture (b, "Gain", [&] { setVal (b, "Gain", 0.0f); }); return; }
        dragBand = b; startF = val (b, "Freq"); startG = val (b, "Gain"); startPos = e.position;
        for (auto* k : { "Freq", "Gain" }) if (auto* p = par (b, k)) p->beginChangeGesture();
        if (e.mods.isAltDown()) startSolo (b);
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragReso >= 0)
        {
            const float fine = e.mods.isShiftDown() ? 0.15f : 1.0f;
            const double f = jlimit (20.0, 20000.0, fOf (xOf (startF) + (e.position.x - startPos.x) * fine));
            const double sc = resoScale(), gShown = jlimit (-15.0, 0.0, dbOf (yOf (startG * sc) + (e.position.y - startPos.y) * fine));
            if (auto* p = proc.apvts.getParameter (pid::eqRn (dragReso, "F"))) p->setValueNotifyingHost (p->convertTo0to1 ((float) f));
            if (auto* p = proc.apvts.getParameter (pid::eqRn (dragReso, "G"))) p->setValueNotifyingHost (p->convertTo0to1 ((float) jlimit (-15.0, -0.1, gShown / sc)));
            repaint(); return;
        }
        if (dragBand < 0) return;
        const float fine = e.mods.isShiftDown() ? 0.15f : 1.0f;
        const float dx = (e.position.x - startPos.x) * fine, dy = (e.position.y - startPos.y) * fine;
        const double f = jlimit (20.0, 20000.0, fOf (xOf (startF) + dx));
        setVal (dragBand, "Freq", (float) f);
        const int t = (int) val (dragBand, "Type");
        if (keq::Band::hasGain (t))
        {
            const double ns = nodeScale (t);
            const double gNew = jlimit (-30.0, 30.0, (double) startG + (dbOf (yOf (startG * ns) + dy) - startG * ns) / ns);
            setVal (dragBand, "Gain", (float) gNew);
        }
        if (soloBand >= 0) updateSolo();
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (dragReso >= 0) { for (auto* k : { "F", "G" }) if (auto* p = proc.apvts.getParameter (pid::eqRn (dragReso, k))) p->endChangeGesture(); dragReso = -1; repaint(); return; }
        if (dragBand >= 0) for (auto* k : { "Freq", "Gain" }) if (auto* p = par (dragBand, k)) p->endChangeGesture();
        dragBand = -1; stopSolo(); repaint();
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (const int ri = resoAt (e.position); ri >= 0)
        {   // Resonanz-Kerbe löschen
            if (auto* p = proc.apvts.getParameter (pid::eqRn (ri, "G"))) { p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (0.0f)); p->endChangeGesture(); }
            hoverReso = -1; repaint(); return;
        }
        if (soloAt (e.position) >= 0) return;
        const int b = bandAt (e.position);
        if (b >= 0) { removeBand (b); return; }
        // neues Band im ersten freien Platz
        int nb = -1; for (int i = 0; i < keq::kBands; ++i) if (val (i, "On") < 0.5f) { nb = i; break; }
        if (nb < 0) return;
        const double f = fOf (e.position.x);
        const int type = f < 35.0 ? keq::LowCut : (f > 15000.0 ? keq::HighCut : keq::Bell);
        auto set = [&] (const char* k, float v) { gesture (nb, k, [&] { setVal (nb, k, v); }); };
        set ("Type", (float) type); set ("Freq", (float) f); set ("Q", 0.71f); set ("Slope", 3.0f); set ("DynR", 0.0f);
        set ("Gain", type == keq::Bell ? (float) jlimit (-30.0, 30.0, dbOf (e.position.y)) : 0.0f);
        set ("On", 1.0f);
        select (nb);
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        int b = bandAt (e.position); if (b < 0) b = selected;
        if (b < 0 || val (b, "On") < 0.5f) return;
        const int t = (int) val (b, "Type");
        if (t == keq::LowCut || t == keq::HighCut)
        {
            const int s = jlimit (0, keq::kSlopeCount - 1, (int) val (b, "Slope") + (w.deltaY > 0 ? 1 : -1));
            gesture (b, "Slope", [&] { setVal (b, "Slope", (float) s); });
        }
        else
        {
            const float q = jlimit (0.1f, 18.0f, val (b, "Q") * std::pow (2.0f, w.deltaY * (e.mods.isShiftDown() ? 0.6f : 2.0f)));
            gesture (b, "Q", [&] { setVal (b, "Q", q); });
        }
        if (soloBand >= 0) updateSolo();
        repaint();
    }
    bool keyPressed (const KeyPress& k) override
    {
        if ((k == KeyPress::deleteKey || k == KeyPress::backspaceKey) && selected >= 0) { removeBand (selected); return true; }
        return false;
    }
    void removeBand (int b)
    {
        gesture (b, "On", [&] { setVal (b, "On", 0.0f); });
        gesture (b, "Gain", [&] { setVal (b, "Gain", 0.0f); });
        gesture (b, "DynR", [&] { setVal (b, "DynR", 0.0f); });
        if (selected == b) select (-1);
        repaint();
    }
    template <class Fn> void gesture (int b, const char* k, Fn&& fn) { if (auto* p = par (b, k)) { p->beginChangeGesture(); fn(); p->endChangeGesture(); } }

    void showMenu (int b)
    {
        PopupMenu m;
        const int t = (int) val (b, "Type");
        for (int i = 0; i < typeNames().size(); ++i) m.addItem (100 + i, typeNames()[i], true, i == t);
        if (t == keq::LowCut || t == keq::HighCut)
        {
            PopupMenu s; const int cur = (int) val (b, "Slope");
            for (int i = 0; i < keq::kSlopeCount; ++i) s.addItem (200 + i, String (keq::kSlopes[i]) + " dB/oct", true, i == cur);
            m.addSubMenu (tr ("Slope", "Steilheit"), s);
        }
        m.addSeparator();
        const bool on = val (b, "On") > 0.5f;
        m.addItem (1, on ? tr ("Bypass band", "Band umgehen") : tr ("Enable band", "Band einschalten"));
        m.addItem (2, tr ("Delete band", "Band löschen"));
        m.addItem (3, tr ("Solo (listen to this band)", "Solo (nur dieses Band hören)"), true, soloLatched && selected == b);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, b] (int r)
        {
            if (r >= 100 && r < 100 + typeNames().size()) gesture (b, "Type", [&] { setVal (b, "Type", (float) (r - 100)); });
            else if (r >= 200 && r < 200 + keq::kSlopeCount) gesture (b, "Slope", [&] { setVal (b, "Slope", (float) (r - 200)); });
            else if (r == 1) gesture (b, "On", [&] { setVal (b, "On", val (b, "On") > 0.5f ? 0.0f : 1.0f); });
            else if (r == 2) removeBand (b);
            else if (r == 3) { select (b); setSoloLatched (! (soloLatched && selected == b)); if (onSoloChanged) onSoloChanged(); }
            if (onSelect) onSelect (selected);
            repaint();
        });
    }

private:
    static constexpr int kOrder = 14, kN = 1 << kOrder;   // 16384 Punkte bei ~48 kHz: 2,9 Hz Raster – auch der Bass ist fein aufgelöst
    static constexpr int kCols = 1600;                    // ein Wert je Bildschirm-Spalte (auch auf 4K)

    void startSolo (int b) { soloBand = b; updateSolo(); }
    void updateSolo()
    {
        if (soloBand < 0) return;
        const int t = (int) val (soloBand, "Type");
        proc.eqSoloHz = val (soloBand, "Freq");
        proc.eqSoloQ = (t == keq::LowCut || t == keq::HighCut || t == keq::LowShelf || t == keq::HighShelf || t == keq::Tilt) ? 0.7f : jmax (0.5f, val (soloBand, "Q"));
        proc.eqSolo = soloBand;
    }
    void stopSolo() { soloBand = -1; if (! soloLatched) proc.eqSolo = -1; }

    void timerCallback() override
    {
        // SOLO gedrückt: das gewählte Band bleibt hörbar und folgt Frequenz/Q (auch beim Drehen an den Reglern unten)
        if (soloLatched && soloBand < 0)
        {
            if (selected >= 0 && val (selected, "On") > 0.5f)
            {
                const int t = (int) val (selected, "Type");
                proc.eqSoloHz = val (selected, "Freq");
                proc.eqSoloQ = (t == keq::LowCut || t == keq::HighCut || t == keq::LowShelf || t == keq::HighShelf || t == keq::Tilt) ? 0.7f : jmax (0.5f, val (selected, "Q"));
                proc.eqSolo = selected;
            }
            else proc.eqSolo = -1;
        }
        if (analyzerMode > 0) { readSpectrum (proc.eqPreRing(), specPre, lastPre); readSpectrum (proc.eqPostRing(), specPost, lastPost); }
        repaint();
    }
    void readSpectrum (const km::SampleRing& ring, std::array<float, kCols>& spec, uint32_t& last)
    {
        const uint32_t w = ring.writeIndex();
        const bool fresh = w != last; last = w;
        if (! fresh) { for (auto& s : spec) s = jmax (-120.0f, s - 1.2f); return; }
        for (int i = 0; i < kN; ++i) { work[(size_t) i] = ring.at (w - (uint32_t) kN + (uint32_t) i) * win[(size_t) i]; work[(size_t) (kN + i)] = 0.0f; }
        fft->performFrequencyOnlyForwardTransform (work.data());
        const double fsr = proc.eqRate(), binHz = fsr / kN;
        // Leistung je Bin, dazu laufende Summe: so lässt sich jedes Frequenzband in einem Schritt mitteln
        const int nb = kN / 2;
        for (int b = 0; b <= nb; ++b) { const double m = work[(size_t) b] * 2.0 / (kN * 0.5); power[(size_t) b] = m * m; }
        cum[0] = 0.0; for (int b = 0; b <= nb; ++b) cum[(size_t) b + 1] = cum[(size_t) b] + power[(size_t) b];
        auto bandPower = [&] (double fa, double fb) -> double
        {
            // Mittel der Leistung zwischen fa und fb, mit anteiligen Rand-Bins (stufenlos, keine Treppen)
            const double a = jlimit (0.0, (double) nb, fa / binHz), b = jlimit (a + 1.0e-6, (double) nb, fb / binHz);
            auto at = [&] (double x) { const int i = jlimit (0, nb, (int) x); const double fr = x - i; return cum[(size_t) i] + fr * power[(size_t) i]; };
            return (at (b + 0.5) - at (a + 0.5)) / (b - a);
        };
        for (int c = 0; c < kCols; ++c)
        {
            const double fc = 20.0 * std::pow (1000.0, (c + 0.5) / kCols);
            // Glättung 1/24 Oktave, mindestens 1,5 Bins breit (im Bass wird zwischen den Bins weich interpoliert)
            const double half = jmax (fc * 0.0145, binHz * 0.75);
            const double pw = bandPower (fc - half, fc + half);
            const float db = 10.0f * (float) std::log10 (pw + 1e-18) + 4.5f * (float) std::log2 (fc / 1000.0);     // +4,5 dB/Okt. Neigung (wie man Stimmen hört)
            float& o = spec[(size_t) c];
            o = db > o ? o + 0.75f * (db - o) : jmax (db, o - 1.2f);          // schnell hoch, weich herunter
        }
    }
    void drawAnalyzer (Graphics& g, Rectangle<float> r)
    {
        auto yA = [&] (float db) { return r.getBottom() - jlimit (0.0f, 1.0f, (db + 90.0f) / 90.0f) * r.getHeight(); };
        const int px = jlimit (64, kCols, (int) r.getWidth());               // eine Stützstelle je Pixel
        auto sample = [&] (const std::array<float, kCols>& s, int i)            // Spalte i (von px) aus den kCols Werten, linear
        {
            const float x = (i + 0.5f) / px * kCols - 0.5f; const int k = jlimit (0, kCols - 2, (int) std::floor (x)); const float fr = jlimit (0.0f, 1.0f, x - k);
            return s[(size_t) k] + fr * (s[(size_t) k + 1] - s[(size_t) k]);
        };
        auto draw = [&] (const std::array<float, kCols>& s, bool filled, Colour c)
        {
            Path p; p.startNewSubPath (r.getX(), r.getBottom());
            for (int i = 0; i < px; ++i) p.lineTo (r.getX() + r.getWidth() * (i + 0.5f) / px, yA (sample (s, i)));
            p.lineTo (r.getRight(), r.getBottom());
            if (filled) { p.closeSubPath(); g.setGradientFill (ColourGradient (c.withAlpha (0.18f), 0, r.getY(), c.withAlpha (0.03f), 0, r.getBottom(), false)); g.fillPath (p); }
            else { g.setColour (c.withAlpha (0.45f)); g.strokePath (p, PathStrokeType (1.2f, PathStrokeType::curved, PathStrokeType::rounded)); }
        };
        if (analyzerMode == 1 || analyzerMode == 3) draw (specPre, analyzerMode == 1, analyzerMode == 1 ? Colours::white : col::orange);
        if (analyzerMode >= 2) { draw (specPost, true, Colours::white); draw (specPost, false, Colours::white); }
    }

    KMVocalPushProcessor& proc;
    std::unique_ptr<dsp::FFT> fft;
    std::vector<float> win, work;
    std::vector<double> power = std::vector<double> ((size_t) kN / 2 + 2), cum = std::vector<double> ((size_t) kN / 2 + 3);
    std::array<float, kCols> specPre {}, specPost {};
    uint32_t lastPre = 0, lastPost = 0;
    int hoverBand = -1, dragBand = -1, soloBand = -1, hoverSolo = -1, hoverReso = -1, dragReso = -1;
public:
    bool soloLatched = false;                    // SOLO-Knopf: gewähltes Band dauerhaft vorhören
    void setSoloLatched (bool on) { soloLatched = on; if (! on && soloBand < 0) proc.eqSolo = -1; repaint(); }
private:
    float startF = 1000, startG = 0; Point<float> startPos;
};

//==============================================================================
// Rückgängig / Wiederholen für den ganzen EQ. Eine Änderung zählt als ein Schritt, sobald die Maus los ist
// und die Werte kurz ruhig stehen (ein ganzer Zieh- oder Mausrad-Vorgang = ein Schritt).
class EqHistory : private Timer
{
public:
    explicit EqHistory (KMVocalPushProcessor& p) : proc (p)
    {
        keys.add (pid::eqOn); keys.add (pid::eqAuto); keys.add (pid::eqOut);
        for (int b = 0; b < keq::kBands; ++b) for (auto* k : { "On", "Type", "Freq", "Gain", "Q", "Slope", "DynR", "DynT" }) keys.add (pid::eqB (b, k));
        committed = now(); startTimerHz (20);
    }
    std::function<void()> onApplied, onState;
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void undo() { settle (true); if (undoStack.empty()) return; redoStack.push_back (committed); apply (undoStack.back()); undoStack.pop_back(); }
    void redo() { settle (true); if (redoStack.empty()) return; undoStack.push_back (committed); apply (redoStack.back()); redoStack.pop_back(); }
private:
    using Snap = std::vector<float>;
    Snap now() const { Snap v; v.reserve ((size_t) keys.size()); for (auto& k : keys) v.push_back (proc.apvts.getRawParameterValue (k)->load()); return v; }
    static bool differs (const Snap& a, const Snap& b) { for (size_t i = 0; i < a.size(); ++i) if (std::abs (a[i] - b[i]) > 1.0e-5f * (1.0f + std::abs (a[i]))) return true; return false; }
    void apply (const Snap& v)
    {
        for (int i = 0; i < keys.size(); ++i)
            if (auto* p = proc.apvts.getParameter (keys[i]); p != nullptr && std::abs (proc.apvts.getRawParameterValue (keys[i])->load() - v[(size_t) i]) > 1.0e-6f)
            { p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (v[(size_t) i])); p->endChangeGesture(); }
        committed = v; pending = false;
        if (onApplied) onApplied();
        if (onState) onState();
    }
    // force = sofort übernehmen (vor Rückgängig), sonst nur, wenn die Maus los ist und die Werte 250 ms ruhig sind
    void settle (bool force)
    {
        const auto cur = now();
        if (! differs (cur, committed)) { pending = false; return; }
        if (! force)
        {
            if (! pending || differs (cur, lastSeen)) { pending = true; lastSeen = cur; since = Time::getMillisecondCounter(); return; }
            if (ModifierKeys::currentModifiers.isAnyMouseButtonDown() || Time::getMillisecondCounter() - since < 250) return;
        }
        undoStack.push_back (committed); if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
        redoStack.clear(); committed = cur; pending = false;
        if (onState) onState();
    }
    void timerCallback() override { settle (false); }

    KMVocalPushProcessor& proc;
    StringArray keys;
    Snap committed, lastSeen; bool pending = false; uint32 since = 0;
    std::vector<Snap> undoStack, redoStack;
};

// Pfeil-Knopf (Rückgängig / Wiederholen)
class ArrowButton : public Button
{
public:
    explicit ArrowButton (bool left) : Button (left ? "undo" : "redo"), isLeft (left) {}
    void paintButton (Graphics& g, bool hi, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Colours::white.withAlpha (down ? 0.16f : hi ? 0.10f : 0.05f)); g.fillRoundedRectangle (r, 7.0f);
        g.setColour (Colours::white.withAlpha (0.14f)); g.drawRoundedRectangle (r, 7.0f, 1.0f);
        const auto c = r.getCentre(); const float s = 6.0f;
        Path p; p.addCentredArc (c.x, c.y + 2.0f, s, s, 0.0f, isLeft ? -MathConstants<float>::halfPi * 1.4f : MathConstants<float>::halfPi * 1.4f, 0.0f, true);
        g.setColour (Colours::white.withAlpha (isEnabled() ? 0.85f : 0.25f)); g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        const float ex = c.x + (isLeft ? -1.0f : 1.0f) * s * std::sin (MathConstants<float>::halfPi * 1.4f), ey = c.y + 2.0f - s * std::cos (MathConstants<float>::halfPi * 1.4f);
        Path h; const float d = isLeft ? 1.0f : -1.0f;
        h.addTriangle (ex - 3.2f * d, ey - 3.6f, ex + 3.6f * d, ey - 1.0f, ex - 1.6f * d, ey + 3.4f);
        g.fillPath (h);
    }
private:
    bool isLeft;
};

//==============================================================================
// Hervorgehobene Bedienelemente: KURVE / REGLER und LEARN (wichtiger als die Feineinstellungen)
inline void drawHero (Graphics& g, Rectangle<float> r, bool on, bool hover, const String& text, float fontSize)
{
    const float rr = r.getHeight() * 0.5f;
    if (on)
    {
        g.setColour (col::orange.withAlpha (0.28f)); g.fillRoundedRectangle (r.expanded (2.5f), rr + 2.5f);   // Schein
        g.setGradientFill (brandGradient (r.getX(), r.getY(), r.getRight(), r.getBottom())); g.fillRoundedRectangle (r, rr);
        g.setColour (Colours::white.withAlpha (0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), rr, 1.0f);
        g.setColour (Colours::white);
    }
    else
    {
        g.setColour (Colours::white.withAlpha (hover ? 0.11f : 0.06f)); g.fillRoundedRectangle (r, rr);
        g.setColour (col::orange.withAlpha (hover ? 0.9f : 0.55f)); g.drawRoundedRectangle (r.reduced (0.5f), rr, 1.3f);
        g.setColour (Colours::white.withAlpha (0.9f));
    }
    g.setFont (font (fontSize, true)); g.drawText (text, r, Justification::centred);
}
class HeroButton : public Button
{
public:
    explicit HeroButton (const String& t) : Button (t) {}
    bool filled = true;                                   // LEARN: immer gefüllt (Hauptfunktion)
    void paintButton (Graphics& g, bool hi, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        if (down) r = r.reduced (1.0f);
        drawHero (g, r, filled || getToggleState(), hi, getButtonText(), 13.5f);
    }
};
class HeroSwitch : public Component                     // zwei Felder an einem Parameter (KURVE / REGLER)
{
public:
    HeroSwitch (AudioProcessorValueTreeState& s, const String& id, StringArray labels) : names (labels)
    {
        att = std::make_unique<ParameterAttachment> (*s.getParameter (id), [this] (float v) { current = roundToInt (v); repaint(); if (onChange) onChange (current); }, nullptr);
        att->sendInitialUpdate();
    }
    std::function<void (int)> onChange;
    int value() const { return current; }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        const float w = r.getWidth() / names.size();
        for (int i = 0; i < names.size(); ++i)
        {
            auto c = Rectangle<float> (r.getX() + i * w, r.getY(), w, r.getHeight()).reduced (2.0f);
            if (i == current) drawHero (g, c, true, false, names[i], 13.0f);
            else { g.setColour (Colours::white.withAlpha (i == hover ? 0.9f : 0.6f)); g.setFont (font (13.0f, true)); g.drawText (names[i], c, Justification::centred); }
        }
    }
    void mouseMove (const MouseEvent& e) override { const int h = (int) (e.position.x / (getWidth() / (float) names.size())); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const MouseEvent& e) override { const int i = jlimit (0, names.size() - 1, (int) (e.position.x / (getWidth() / (float) names.size()))); att->setValueAsCompleteGesture ((float) i); }
private:
    StringArray names; int current = 0, hover = -1; std::unique_ptr<ParameterAttachment> att;
};

//==============================================================================
// Regler-Ansicht: nur Knöpfe, keine Kurve – entscheiden mit den Ohren
class KnobEqPanel : public Component
{
public:
    explicit KnobEqPanel (AudioProcessorValueTreeState& s)
        : lc (s, pid::kLcF, tr ("FREQ", "FREQUENZ")), hc (s, pid::kHcF, tr ("FREQ", "FREQUENZ"))
    {
        struct D { const String* g; const String* f; const String* sw; StringArray names; };
        const D d[4] = { { &pid::kLoG, &pid::kLoF, &pid::kLoBell, { "SHELF", tr ("BELL", "GLOCKE") } },
                         { &pid::kM1G, &pid::kM1F, &pid::kM1Nar, { tr ("WIDE", "BREIT"), tr ("NARROW", "SCHMAL") } },
                         { &pid::kM2G, &pid::kM2F, &pid::kM2Nar, { tr ("WIDE", "BREIT"), tr ("NARROW", "SCHMAL") } },
                         { &pid::kHiG, &pid::kHiF, &pid::kHiBell, { "SHELF", tr ("BELL", "GLOCKE") } } };
        for (int i = 0; i < 4; ++i)
        {
            gainK[(size_t) i] = std::make_unique<Knob> (s, *d[i].g, "GAIN", 11.5f);
            freqK[(size_t) i] = std::make_unique<Knob> (s, *d[i].f, tr ("FREQ", "FREQUENZ"));
            shape[(size_t) i] = std::make_unique<TileSelector> (s, *d[i].sw, d[i].names, 2);
            addAndMakeVisible (*gainK[(size_t) i]); addAndMakeVisible (*freqK[(size_t) i]); addAndMakeVisible (*shape[(size_t) i]);
        }
        addAndMakeVisible (lc); addAndMakeVisible (hc);
    }
    void paint (Graphics& g) override
    {
        const String names[6] = { "LOW CUT", "LOW", "MID 1", "MID 2", "HIGH", "HIGH CUT" };
        for (int c = 0; c < 6; ++c)
        {
            auto r = col (c).toFloat().reduced (5.0f, 0.0f);
            const bool band = c >= 1 && c <= 4;
            g.setColour (Colours::white.withAlpha (band ? 0.035f : 0.02f)); g.fillRoundedRectangle (r, 14.0f);
            g.setColour (Colours::white.withAlpha (0.07f)); g.drawRoundedRectangle (r, 14.0f, 1.0f);
            g.setColour (band ? th().text : col::sDim); g.setFont (font (14.0f, true));
            g.drawText (names[c], r.withHeight (40.0f).translated (0, 10), Justification::centred);
        }
        g.setColour (col::sDim); g.setFont (font (10.0f, false));
        g.drawText (tr ("Knob view: no curve on purpose – decide with your ears.", "Regler-Ansicht: absichtlich ohne Kurve – entscheide mit den Ohren."),
                    getLocalBounds().removeFromBottom (18).toFloat(), Justification::centred);
    }
    void resized() override
    {
        for (int c = 0; c < 6; ++c)
        {
            auto r = col (c).reduced (14, 0); r.removeFromTop (52); r.removeFromBottom (28);
            if (c == 0 || c == 5) { auto& k = c == 0 ? lc : hc; k.setBounds (r.withSizeKeepingCentre (jmin (r.getWidth(), 130), 150)); continue; }
            const int i = c - 1;
            const int gk = jmin (r.getWidth(), 170);
            gainK[(size_t) i]->setBounds (r.removeFromTop (gk).withSizeKeepingCentre (gk, gk));
            r.removeFromTop (10);
            shape[(size_t) i]->setBounds (r.removeFromTop (30).withSizeKeepingCentre (jmin (r.getWidth(), 170), 30));
            r.removeFromTop (12);
            freqK[(size_t) i]->setBounds (r.withSizeKeepingCentre (jmin (r.getWidth(), 120), jmin (r.getHeight(), 120)));
        }
    }
private:
    Rectangle<int> col (int c) const
    {
        // Schnitt-Spalten schmaler, die vier Bänder breiter
        const float W = (float) getWidth(), u = W / (4 * 1.0f + 2 * 0.62f);
        float x = 0; for (int i = 0; i < c; ++i) x += (i == 0 || i == 5) ? 0.62f * u : u;
        const float w = (c == 0 || c == 5) ? 0.62f * u : u;
        return Rectangle<float> (x, 0.0f, w, (float) getHeight() - 20.0f).toNearestInt();
    }
    std::array<std::unique_ptr<Knob>, 4> gainK, freqK; std::array<std::unique_ptr<TileSelector>, 4> shape;
    Knob lc, hc;
};

//==============================================================================
// Das Fenster (liegt über dem ganzen Plugin)
class EqWindow : public Component, private Timer
{
public:
    EqWindow (KMVocalPushProcessor& p) : proc (p), graph (p), history (p), eqPower (p.apvts, pid::eqOn), autoGain (p.apvts, pid::eqAuto, "AUTO GAIN"),
                                         output (p.apvts, pid::eqOut, tr ("OUTPUT", "AUSGANG")),
                                         resoPower (p.apvts, pid::eqResoOn), knobPanel (p.apvts),
                                         viewSel (p.apvts, pid::eqView, StringArray { tr ("GRAPH", "KURVE"), tr ("KNOBS", "REGLER") }),
                                         resoModes (p.apvts, pid::eqResoMode, StringArray { tr ("FIXED", "FEST"), tr ("DYNAMIC", "DYNAMISCH"), tr ("FOLLOW", "FOLGEN") }, 3)
    {
        // ---- RESONANZEN: an/aus, Art, Stärke, neu lernen
        for (auto* c : std::initializer_list<Component*> { &resoPower, &resoModes, &resoAmt, &relearnBtn, &learnBtn, &previewBtn, &acceptBtn, &rejectBtn }) addAndMakeVisible (c);
        resoAmt.setSliderStyle (Slider::LinearHorizontal); resoAmt.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        resoAmtAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, pid::eqResoAmt, resoAmt);
        resoAmt.setTooltip (tr ("STRENGTH of all resonance notches", "STÄRKE aller Resonanz-Kerben"));
        resoPower.setTooltip (tr ("RESONANCES on/off", "RESONANZEN an/aus"));
        relearnBtn.setTooltip (tr ("Listen again and find the fixed resonances (play the vocal, ~15 s)", "Neu zuhören und die festen Resonanzen finden (Gesang abspielen, ~15 s)"));
        relearnBtn.onClick = [this] { startResoLearn(); };
        resoModeAtt = std::make_unique<ParameterAttachment> (*p.apvts.getParameter (pid::eqResoMode), [this] (float) { resoChanged(); }, nullptr);
        resoOnAtt = std::make_unique<ParameterAttachment> (*p.apvts.getParameter (pid::eqResoOn), [this] (float) { resoChanged(); }, nullptr);
        // ---- LEARN: zuhören, Kurve vorschlagen, vorhören, annehmen / ablehnen
        learnBtn.setTooltip (tr ("LEARN: listens to the vocal (~20 s of singing) and suggests an EQ curve", "LEARN: hört der Stimme zu (~20 s Gesang) und schlägt eine EQ-Kurve vor"));
        learnBtn.onClick = [this] { if (learnState == 1) stopLearn (false); else startLearn(); };
        previewBtn.setClickingTogglesState (true);
        previewBtn.setColour (TextButton::buttonOnColourId, col::gold); previewBtn.setColour (TextButton::textColourOnId, Colour (0xff120a04));
        previewBtn.setTooltip (tr ("Listen to the suggestion (A/B)", "Vorschlag vorhören (A/B)"));
        previewBtn.onClick = [this] { setPreview (previewBtn.getToggleState()); };
        addAndMakeVisible (learnAmt);
        learnAmt.setSliderStyle (Slider::LinearHorizontal); learnAmt.setRange (0.0, 100.0, 1.0); learnAmt.setValue (100.0, dontSendNotification);
        learnAmt.setTextBoxStyle (Slider::TextBoxRight, false, 46, 18); learnAmt.setTextValueSuffix (" %");
        learnAmt.setTooltip (tr ("STRENGTH of the suggestion: 100 % = exactly the suggestion, 0 % = no change", "STÄRKE des Vorschlags: 100 % = genau der Vorschlag, 0 % = keine Veränderung"));
        learnAmt.onValueChange = [this] { if (previewing) { previewing = false; setPreview (true); } };
        acceptBtn.onClick = [this] { if (! previewing) setPreview (true); finishLearn(); };
        rejectBtn.onClick = [this] { setPreview (false); finishLearn(); };
        addChildComponent (knobPanel); addAndMakeVisible (viewSel);
        kvState = viewSel.value() == 1;
        viewSel.onChange = [this] (int v) { kvState = v == 1; viewChanged(); };     // Wert direkt aus dem Schalter (nicht verzögert)
        startTimerHz (20);
        addAndMakeVisible (graph);
        graph.onSelect = [this] (int b) { bindBand (b); };
        for (auto* c : std::initializer_list<Component*> { &eqPower, &autoGain, &output, &closeBtn, &anaSel, &rangeSel }) addAndMakeVisible (c);
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        closeBtn.setTooltip (tr ("Close (Esc)", "Schließen (Esc)"));
        autoGain.setTooltip (tr ("AUTO GAIN keeps the loudness the same while you EQ – so you judge the sound, not the volume.",
                                 "AUTO GAIN hält die Lautheit gleich, während du einstellst – so beurteilst du den Klang, nicht die Lautstärke."));
        anaSel.items = { "OFF", "PRE", "POST", "PRE+POST" }; anaSel.current = 2;
        anaSel.onChange = [this] (int i) { graph.analyzerMode = i; graph.repaint(); };
        rangeSel.items = { "6 dB", "12 dB", "18 dB", "30 dB" }; rangeSel.current = 2;
        rangeSel.onChange = [this] (int i) { static const float r[] = { 6, 12, 18, 30 }; graph.range = r[i]; graph.repaint(); };
        addAndMakeVisible (bandOn); addAndMakeVisible (delBtn); addAndMakeVisible (soloBtn);
        bandOn.setClickingTogglesState (true);
        delBtn.onClick = [this] { if (graph.selected >= 0) graph.removeBand (graph.selected); };
        soloBtn.setClickingTogglesState (true);
        soloBtn.setColour (TextButton::buttonOnColourId, col::gold);
        soloBtn.setColour (TextButton::textColourOnId, Colour (0xff120a04));
        soloBtn.setTooltip (tr ("SOLO: hear only the selected band (follows frequency and Q). Alt + drag does the same while dragging.",
                                "SOLO: nur das gewählte Band hören (folgt Frequenz und Q). Alt + Ziehen macht das kurz beim Ziehen."));
        soloBtn.onClick = [this] { graph.setSoloLatched (soloBtn.getToggleState()); };
        graph.onSoloChanged = [this] { soloBtn.setToggleState (graph.soloLatched, dontSendNotification); };
        // Rückgängig / Wiederholen (Strg+Z, Strg+Y oder Strg+Umschalt+Z) – auch als Pfeile oben
        for (auto* b : { &undoBtn, &redoBtn }) { addAndMakeVisible (b); b->setWantsKeyboardFocus (false); }
        undoBtn.setTooltip (tr ("Undo (Ctrl+Z)", "Rückgängig (Strg+Z)")); redoBtn.setTooltip (tr ("Redo (Ctrl+Y)", "Wiederholen (Strg+Y)"));
        undoBtn.onClick = [this] { history.undo(); }; redoBtn.onClick = [this] { history.redo(); };
        history.onApplied = [this] { bindBand (graph.selected); graph.repaint(); repaint(); };
        history.onState = [this] { undoBtn.setEnabled (history.canUndo()); redoBtn.setEnabled (history.canRedo()); };
        history.onState();
        setWantsKeyboardFocus (true);
        bindBand (-1);
        proc.setEqView (true);
        updateButtons();
        resoChanged();                                         // FEST/DYNAMISCH ohne gelernte Kerben: gleich zuhören
    }
    ~EqWindow() override { stopTimer(); if (previewing) applySnap (before); proc.setEqView (false); proc.eqSolo = -1; }

    std::function<void()> onClose;
    void selectForShot (int b) { graph.select (b); }
    void learnForShot() { startLearn(); }

    void paint (Graphics& g) override
    {
        g.setColour (Colours::black.withAlpha (0.55f)); g.fillRect (getLocalBounds());
        auto pr = panel().toFloat();
        g.setColour (Colour (0xff0e1016)); g.fillRoundedRectangle (pr, 22.0f);
        drawGlassCard (g, pr, "", "");
        // Titel
        g.setColour (th().text); g.setFont (font (17.0f, true));
        g.drawText ("MANUAL EQ", Rectangle<float> (pr.getX() + 52, pr.getY() + 14, 200, 26), Justification::centredLeft);
        g.setColour (col::sDim); g.setFont (font (10.0f, false));
        if (! knobView())
        {
            g.drawText (tr ("ANALYZER", "ANALYZER"), anaSel.getBounds().toFloat().translated (-64, 0).withWidth (60), Justification::centredRight);
            g.drawText (tr ("RANGE", "BEREICH"), rangeSel.getBounds().toFloat().translated (-60, 0).withWidth (56), Justification::centredRight);
        }
        // Leiste RESONANZEN / LEARN
        {
            auto tb = toolbar().toFloat();
            g.setColour (Colours::white.withAlpha (0.035f)); g.fillRoundedRectangle (tb, 10.0f);
            g.setColour (resoColour); g.setFont (font (10.5f, true));
            g.drawText (tr ("RESONANCES", "RESONANZEN"), Rectangle<float> ((float) resoPower.getRight() + 6, tb.getY(), 100, tb.getHeight()), Justification::centredLeft);
            g.setColour (col::sDim); g.setFont (font (10.0f, true));
            g.drawText (tr ("STRENGTH", "STÄRKE"), Rectangle<float> ((float) resoAmt.getX() - 62, tb.getY(), 58, tb.getHeight()), Justification::centredRight);
            g.drawText (String (roundToInt (resoAmt.getValue())) + " %", Rectangle<float> ((float) resoAmt.getRight() + 4, tb.getY(), 40, tb.getHeight()), Justification::centredLeft);
            g.setColour (Colours::white.withAlpha (0.08f)); g.fillRect ((float) learnBtn.getX() - 14.0f, tb.getY() + 6, 1.0f, tb.getHeight() - 12);

        }
        if (knobView()) return;                                // Regler-Ansicht: keine Band-Leiste
        // Leiste unten
        auto strip = stripArea().toFloat();
        g.setColour (Colours::white.withAlpha (0.06f)); g.fillRect (strip.getX(), strip.getY() - 8, strip.getWidth(), 1.0f);
        g.setColour (col::sDim); g.setFont (font (10.0f, true));
        g.drawText (tr ("BANDS", "BÄNDER"), Rectangle<float> (strip.getX(), strip.getY(), 200, 14), Justification::centredLeft);
        if (graph.selected < 0)
        {
            g.setColour (col::sDim); g.setFont (font (11.0f, false));
            g.drawText (tr ("Select a band (click a point or a number) to edit it here.", "Band auswählen (Punkt oder Nummer anklicken), um es hier einzustellen."),
                        strip.withTrimmedLeft (330).withTrimmedRight (120), Justification::centred);
        }
        else
        {
            g.setColour (bandColour (graph.selected)); g.setFont (font (10.0f, true));
            g.drawText (tr ("BAND ", "BAND ") + String (graph.selected + 1), Rectangle<float> (strip.getX() + 330, strip.getY(), 120, 14), Justification::centredLeft);
            g.setColour (col::sDim);
            g.drawText (tr ("TYPE", "TYP"), Rectangle<float> (strip.getX() + 330, strip.getY() + 18, 60, 14), Justification::centredLeft);
            if (slopeTiles != nullptr && slopeTiles->isVisible()) g.drawText (tr ("SLOPE", "STEILHEIT"), slopeTiles->getBounds().toFloat().translated (0, -16).withHeight (14), Justification::centredLeft);
            if (dynR != nullptr && dynR->isVisible())
                g.drawText ((int) graph.val (graph.selected, "Mode") == 2 ? tr ("SPECTRAL", "SPEKTRAL") : tr ("DYNAMIC", "DYNAMISCH"), Rectangle<float> ((float) dynR->getX(), strip.getY(), 200, 14), Justification::centredLeft);
            if (modeTiles != nullptr && modeTiles->isVisible())
                { g.setColour (col::sDim); g.drawText (tr ("BAND MODE", "BAND-MODUS"), Rectangle<float> (strip.getX() + 2, strip.getY() + 94, 200, 12), Justification::centredLeft); }
        }
        // Band-Chips einfärben
        for (int b = 0; b < keq::kBands; ++b)
        {
            auto cb = chip (b).toFloat().reduced (1.0f);
            const bool on = graph.val (b, "On") > 0.5f, sel = b == graph.selected;
            g.setColour (on ? bandColour (b).withAlpha (sel ? 0.95f : 0.55f) : Colours::white.withAlpha (sel ? 0.12f : 0.04f)); g.fillRoundedRectangle (cb, 8.0f);
            g.setColour (sel ? Colours::white : bandColour (b).withAlpha (on ? 0.9f : 0.5f)); g.drawRoundedRectangle (cb, 8.0f, sel ? 1.5f : 1.0f);
            g.setColour (on ? Colour (0xff120a04) : bandColour (b)); g.setFont (font (11.0f, true));
            g.drawText (String (b + 1), cb, Justification::centred);
        }
    }
    void resized() override
    {
        auto pr = panel();
        eqPower.setBounds (pr.getX() + 18, pr.getY() + 15, 24, 24);
        closeBtn.setBounds (pr.getRight() - 46, pr.getY() + 13, 28, 28);
        autoGain.setBounds (closeBtn.getX() - 130, pr.getY() + 15, 110, 24);
        undoBtn.setBounds (pr.getX() + 196, pr.getY() + 15, 30, 24); redoBtn.setBounds (undoBtn.getRight() + 4, pr.getY() + 15, 30, 24);
        viewSel.setBounds (redoBtn.getRight() + 16, pr.getY() + 9, 210, 36);
        rangeSel.setBounds (autoGain.getX() - 20 - 200, pr.getY() + 15, 200, 24);
        anaSel.setBounds (rangeSel.getX() - 64 - 240, pr.getY() + 15, 240, 24);
        {   // Leiste RESONANZEN (links) und LEARN (rechts)
            auto tb = toolbar(); const int y = tb.getY() + 4, h = tb.getHeight() - 8;
            resoPower.setBounds (tb.getX() + 8, tb.getY() + (tb.getHeight() - 22) / 2, 22, 22);
            resoModes.setBounds (resoPower.getRight() + 104, y - 2, 252, h + 4);
            resoAmt.setBounds (resoModes.getRight() + 76, y, 120, h);
            relearnBtn.setBounds (resoAmt.getRight() + 50, y, 150, h);
            learnBtn.setBounds (tb.getRight() - 4 - 190, tb.getY() + 1, 190, tb.getHeight() - 2);
        }
        graph.setBounds (pr.getX() + 16, toolbar().getBottom() + 6, pr.getWidth() - 32, pr.getBottom() - 190 - (toolbar().getBottom() + 6));
        {   // LEARN-Leiste oben rechts im Feld: STÄRKE, VORHÖREN, ANNEHMEN, ABLEHNEN
            const int bw = 92, bh = 26, y = graph.getY() + 10;
            rejectBtn.setBounds (graph.getRight() - 46 - bw, y, bw, bh);
            acceptBtn.setBounds (rejectBtn.getX() - 6 - bw, y, bw, bh);
            previewBtn.setBounds (acceptBtn.getX() - 6 - bw, y, bw, bh);
            learnAmt.setBounds (previewBtn.getX() - 14 - 200, y, 200, bh);
            graph.suggestBox = learnState == 2 && ! knobView() ? Rectangle<int> (learnAmt.getX() - 96, y - 6, rejectBtn.getRight() + 8 - (learnAmt.getX() - 96), bh + 12).translated (-graph.getX(), -graph.getY()).toFloat() : Rectangle<float>();
        }
        auto s = stripArea();
        output.setBounds (s.getRight() - 84, s.getY() + 8, 84, s.getHeight() - 10);
        knobPanel.setBounds (graph.getX(), graph.getY(), graph.getWidth() - 100, s.getBottom() - graph.getY());
        if (knobView()) output.setBounds (graph.getRight() - 90, s.getY() + 8, 84, s.getHeight() - 10);
        layoutBand();
    }
    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::escapeKey) { if (onClose) onClose(); return true; }
        const auto m = k.getModifiers(); const int kc = k.getKeyCode();
        if (m.isCommandDown() && (kc == 'Z' || kc == 'z')) { if (m.isShiftDown()) history.redo(); else history.undo(); return true; }
        if (m.isCommandDown() && (kc == 'Y' || kc == 'y')) { history.redo(); return true; }
        if (! m.isAnyModifierKeyDown() && (kc == 'S' || kc == 's') && graph.selected >= 0) { soloBtn.setToggleState (! soloBtn.getToggleState(), sendNotification); return true; }
        return graph.keyPressed (k);
    }
    void mouseDown (const MouseEvent& e) override
    {
        if (! panel().contains (e.getPosition())) { if (onClose) onClose(); return; }
        if (! knobView()) for (int b = 0; b < keq::kBands; ++b) if (chip (b).contains (e.getPosition())) { graph.select (b); return; }
    }

private:
    Rectangle<int> panel() const { return getLocalBounds().reduced (60, 40); }
    Rectangle<int> toolbar() const { auto pr = panel(); return { pr.getX() + 16, pr.getY() + 52, pr.getWidth() - 32, 40 }; }
    Rectangle<int> chip (int b) const { auto s = stripArea(); return { s.getX() + (b % 4) * 74, s.getY() + 20 + (b / 4) * 40, 66, 32 }; }
    Rectangle<int> stripArea() const { auto pr = panel(); return { pr.getX() + 20, pr.getBottom() - 176, pr.getWidth() - 40, 160 }; }

    void bindBand (int b)
    {
        if (knobView()) b = -1;                                 // Regler-Ansicht: keine Band-Leiste
        typeTiles.reset(); slopeTiles.reset(); freq.reset(); gain.reset(); q.reset(); dynR.reset(); dynT.reset(); onAtt.reset(); modeAtt.reset(); modeTiles.reset();
        bandOn.setVisible (b >= 0); delBtn.setVisible (b >= 0); soloBtn.setVisible (b >= 0);
        if (b >= 0)
        {
            typeTiles = std::make_unique<TileSelector> (proc.apvts, pid::eqB (b, "Type"), typeNames(), 4);
            StringArray sl; for (int s : keq::kSlopes) sl.add (String (s));
            slopeTiles = std::make_unique<TileSelector> (proc.apvts, pid::eqB (b, "Slope"), sl, 4);
            freq = std::make_unique<Knob> (proc.apvts, pid::eqB (b, "Freq"), tr ("FREQ", "FREQUENZ"));
            gain = std::make_unique<Knob> (proc.apvts, pid::eqB (b, "Gain"), "GAIN");
            q    = std::make_unique<Knob> (proc.apvts, pid::eqB (b, "Q"), "Q");
            dynR = std::make_unique<Knob> (proc.apvts, pid::eqB (b, "DynR"), tr ("RANGE", "BEREICH"));
            dynT = std::make_unique<Knob> (proc.apvts, pid::eqB (b, "DynT"), tr ("THRESHOLD", "SCHWELLE"));
            dynR->setTooltip (tr ("Dynamic: the band only acts when it gets loud (negative = cut when loud, e.g. harshness). 0 = static.",
                                  "Dynamisch: das Band greift erst, wenn es dort laut wird (negativ = absenken, wenn laut – z. B. Härten). 0 = statisch."));
            for (auto* c : std::initializer_list<Component*> { typeTiles.get(), slopeTiles.get(), freq.get(), gain.get(), q.get(), dynR.get(), dynT.get() }) addAndMakeVisible (c);
            onAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, pid::eqB (b, "On"), bandOn);
            typeAtt = std::make_unique<ParameterAttachment> (*proc.apvts.getParameter (pid::eqB (b, "Type")), [this] (float) { layoutBand(); repaint(); }, nullptr);
            modeTiles = std::make_unique<TileSelector> (proc.apvts, pid::eqB (b, "Mode"), StringArray { tr ("STATIC", "STATISCH"), tr ("DYNAMIC", "DYNAMISCH"), tr ("SPECTRAL", "SPEKTRAL") }, 3);
            addAndMakeVisible (*modeTiles);
            Component::SafePointer<EqWindow> self (this);
            modeAtt = std::make_unique<ParameterAttachment> (*proc.apvts.getParameter (pid::eqB (b, "Mode")), [this, self, b] (float v)
            {
                // DYNAMISCH / SPEKTRAL ohne Bereich hätte keine Wirkung: dann einen sinnvollen Startwert setzen
                if (roundToInt (v) > 0 && std::abs (graph.val (b, "DynR")) < 0.05f)
                    MessageManager::callAsync ([self, b] { if (auto* w = self.getComponent()) w->graph.gesture (b, "DynR", [w, b] { w->graph.setVal (b, "DynR", -6.0f); }); });
                layoutBand(); repaint();
            }, nullptr);
        }
        else typeAtt.reset();
        layoutBand();
        repaint();
    }
    void layoutBand()
    {
        if (typeTiles == nullptr) return;
        auto s = stripArea();
        const int b = graph.selected; if (b < 0) return;
        const int t = (int) graph.val (b, "Type");
        const bool cut = t == keq::LowCut || t == keq::HighCut, hasG = keq::Band::hasGain (t), hasQ = t != keq::Tilt;
        int x = s.getX() + 330;
        typeTiles->setBounds (x, s.getY() + 34, 280, 60);
        slopeTiles->setBounds (x, s.getY() + 116, 280, 40); slopeTiles->setVisible (cut);
        x += 294;
        const int kw = 88, kh = s.getHeight() - 10;
        freq->setBounds (x, s.getY() + 8, kw, kh); x += kw;
        gain->setBounds (x, s.getY() + 8, kw, kh); gain->setVisible (hasG); if (hasG) x += kw;
        q->setBounds (x, s.getY() + 8, kw, kh); q->setVisible (hasQ); if (hasQ) x += kw;
        x += 10;
        const int md = (int) graph.val (b, "Mode");
        const bool dynOk = hasG || t == keq::Notch;
        dynR->setBounds (x, s.getY() + 18, 80, kh - 10); dynR->setVisible (dynOk && md > 0); dynT->setBounds (x + 80, s.getY() + 18, 80, kh - 10); dynT->setVisible (dynOk && md > 0);
        if (modeTiles != nullptr) { modeTiles->setBounds (s.getX(), s.getY() + 106, 290, 30); modeTiles->setVisible (! cut && t != keq::Tilt); }
        const int bx = output.getX() - 8 - 96;
        bandOn.setButtonText (tr ("BAND ON", "BAND AN")); bandOn.setBounds (bx, s.getY() + 24, 96, 26);
        soloBtn.setBounds (bx, s.getY() + 58, 96, 26);
        delBtn.setBounds (bx, s.getY() + 92, 96, 26);
    }

    // ================================================================ RESONANZEN lernen / LEARN
    void resoChanged()
    {
        bool any = false; for (int i = 0; i < 6; ++i) any |= graph.rn (i, "G") < -0.05f;
        if (graph.resoOn() && graph.resoMode() < 2 && ! any && ! resoListen.isRunning()) startResoLearn();
        updateButtons(); repaint();
    }
    void startResoLearn()
    {
        if (! graph.resoOn()) if (auto* pr = proc.apvts.getParameter (pid::eqResoOn)) pr->setValueNotifyingHost (1.0f);
        resoListen.start (proc.eqRate(), proc.eqPreRing().writeIndex());
        updateButtons();
    }
    void finishResoLearn()
    {
        resoListen.stop();
        auto res = km::eq::findResonances (resoListen);
        if (res.empty()) res = km::eq::findResonances (resoListen, 4, 0.45);      // nichts Eindeutiges: etwas großzügiger, höchstens 4
        for (int i = 0; i < 6; ++i)
        {
            auto set = [&] (const char* k, float v) { if (auto* pr = proc.apvts.getParameter (pid::eqRn (i, k))) { pr->beginChangeGesture(); pr->setValueNotifyingHost (pr->convertTo0to1 (v)); pr->endChangeGesture(); } };
            if (i < (int) res.size()) { set ("F", (float) res[(size_t) i].freq); set ("Q", (float) res[(size_t) i].q); set ("G", (float) -jmin (8.0, 1.0 + 1.1 * res[(size_t) i].excessDb)); }
            else set ("G", 0.0f);
        }
        resoMsg = res.empty() ? tr ("No fixed resonances found – try FOLLOW", "Keine festen Resonanzen gefunden – probier FOLGEN")
                              : String ((int) res.size()) + tr (" resonances found", " Resonanzen gefunden");
        resoMsgUntil = Time::getMillisecondCounter() + 5000;
    }
    std::vector<float> snap() const
    {
        std::vector<float> v; const char* k[9] = { "On", "Type", "Freq", "Gain", "Q", "Slope", "DynR", "DynT", "Mode" };
        for (int b = 0; b < keq::kBands; ++b) for (auto* kk : k) v.push_back (graph.val (b, kk));
        return v;
    }
    void applySnap (const std::vector<float>& v)
    {
        const char* k[9] = { "On", "Type", "Freq", "Gain", "Q", "Slope", "DynR", "DynT", "Mode" }; size_t i = 0;
        for (int b = 0; b < keq::kBands; ++b) for (auto* kk : k) { if (i < v.size() && std::abs (graph.val (b, kk) - v[i]) > 1.0e-6f) graph.gesture (b, kk, [&] { graph.setVal (b, kk, v[i]); }); ++i; }
    }
    void startLearn()
    {
        if (previewing) setPreview (false);
        learnListen.start (proc.eqRate(), proc.eqPreRing().writeIndex());
        learnState = 1; graph.showSuggest = false; updateButtons();
    }
    void stopLearn (bool) { learnListen.stop(); learnState = 0; graph.showSuggest = false; updateButtons(); }
    void computeSuggestion()
    {
        learnListen.stop();
        suggestion = km::eq::suggestEq (learnListen.ltas(), learnListen.binHz(), learnListen.f0Percentile (0.1), learnListen.f0Percentile (0.5));
        learnAmt.setValue (100.0, dontSendNotification);
        graph.suggest = suggestion; graph.showSuggest = true; learnState = 2;
        before = snap();
        setPreview (true);                                   // gleich hören, was er vorschlägt
        updateButtons();
    }
    void setPreview (bool on)
    {
        if (learnState < 2) return;
        if (on == previewing) { previewBtn.setToggleState (on, dontSendNotification); return; }
        previewing = on;
        if (on)
        {
            std::vector<float> v = before; const size_t per = 9;
            for (int b = 0; b < keq::kBands; ++b)
            {
                float* x = v.data() + b * per;
                if (b < (int) suggestion.size())
                {
                    // Stärke: Gain anteilig, Low Cut / High Cut wandern von ganz außen auf ihre Stelle
                    const auto& sp = suggestion[(size_t) b]; const double a = learnAmt.getValue() / 100.0;
                    double f = sp.freq, gn = sp.gainDb * a;
                    if (sp.type == keq::LowCut) f = 20.0 * std::pow (sp.freq / 20.0, a);
                    if (sp.type == keq::HighCut) f = 20000.0 * std::pow (sp.freq / 20000.0, a);
                    x[0] = 1.0f; x[1] = (float) sp.type; x[2] = (float) f; x[3] = (float) gn; x[4] = (float) sp.q; x[5] = (float) sp.slope; x[6] = 0.0f; x[8] = 0.0f;
                }
                else { x[0] = 0.0f; x[3] = 0.0f; x[6] = 0.0f; x[8] = 0.0f; }
            }
            applySnap (v);
        }
        else applySnap (before);
        previewBtn.setToggleState (on, dontSendNotification);
        bindBand (graph.selected); graph.repaint();
    }
    void finishLearn()
    {
        learnState = 0; previewing = false; graph.showSuggest = false; suggestion.clear();
        updateButtons(); bindBand (graph.selected); graph.repaint();
    }
    bool knobView() const { return kvState; }
    void viewChanged()
    {
        if (knobView()) { if (learnState != 0) { setPreview (false); finishLearn(); } graph.setSoloLatched (false); proc.eqSolo = -1; soloBtn.setToggleState (false, dontSendNotification); }
        bindBand (knobView() ? -1 : graph.selected);
        updateButtons();
    }
    void updateButtons()
    {
        const bool fixedModes = graph.resoOn() && graph.resoMode() < 2;
        relearnBtn.setVisible (fixedModes); relearnBtn.setEnabled (! resoListen.isRunning());
        for (auto* c : std::initializer_list<Component*> { &previewBtn, &acceptBtn, &rejectBtn, &learnAmt }) { c->setVisible (learnState == 2 && ! knobView()); c->toFront (false); }
        const bool kv = knobView();
        graph.setVisible (! kv); knobPanel.setVisible (kv); learnBtn.setVisible (! kv); anaSel.setVisible (! kv); rangeSel.setVisible (! kv);
        learnBtn.setButtonText (learnState == 1 ? tr ("STOP", "STOPP") : (learnState == 2 ? tr ("AGAIN", "NOCHMAL") : "LEARN"));
        learnBtn.setToggleState (learnState == 1, dontSendNotification);
        resized(); repaint();
    }
    void timerCallback() override
    {
        String st;
        if (resoListen.isRunning())
        {
            resoListen.feed (proc.eqPreRing());
            const int pc = jmin (99, roundToInt (100.0 * resoListen.seconds() / kResoSec));
            st = tr ("RESONANCES: listening … ", "RESONANZEN: höre zu … ") + String (pc) + " %" + (resoListen.seconds() < 0.1 ? tr ("  (play the vocal)", "  (Gesang abspielen)") : String());
            if (resoListen.seconds() >= kResoSec) { finishResoLearn(); updateButtons(); }
        }
        else if (Time::getMillisecondCounter() < resoMsgUntil) st = resoMsg;
        else if (graph.resoOn() && graph.resoMode() < 2)
        {
            bool any = false; for (int i = 0; i < 6; ++i) any |= graph.rn (i, "G") < -0.05f;
            if (! any) st = tr ("RESONANCES: nothing learned yet – click LEARN AGAIN and play the vocal", "RESONANZEN: noch nichts gelernt – NEU LERNEN klicken und Gesang abspielen");
        }
        if (learnState == 1)
        {
            learnListen.feed (proc.eqPreRing());
            const int pc = jmin (99, roundToInt (100.0 * learnListen.seconds() / kLearnSec));
            st = "LEARN: " + tr ("listening to the vocal … ", "höre der Stimme zu … ") + String (pc) + " %" + (learnListen.seconds() < 0.1 ? tr ("  (play the vocal)", "  (Gesang abspielen)") : String());
            if (learnListen.seconds() >= kLearnSec) computeSuggestion();
        }
        else if (learnState == 2) st = previewing ? tr ("LEARN: you hear the suggestion (dashed) – ACCEPT or REJECT", "LEARN: du hörst den Vorschlag (gestrichelt) – ANNEHMEN oder ABLEHNEN")
                                                  : tr ("LEARN: you hear your EQ – LISTEN for the suggestion", "LEARN: du hörst deinen EQ – VORHÖREN für den Vorschlag");
        if (st != graph.statusText) { graph.statusText = st; graph.repaint(); }
    }
    String resoMsg; uint32 resoMsgUntil = 0;

    // kleine Segment-Auswahl ohne Parameter
    struct Seg : public Component
    {
        StringArray items; int current = 0; std::function<void (int)> onChange;
        void paint (Graphics& g) override
        {
            const float w = (float) getWidth() / items.size();
            for (int i = 0; i < items.size(); ++i)
            {
                auto r = Rectangle<float> (i * w, 0, w, (float) getHeight()).reduced (2.0f, 1.0f);
                kmui::LookAndFeel::drawTile (g, r, i == current, false, 8.0f);
                g.setColour (kmui::LookAndFeel::tileText (i == current)); g.setFont (font (10.0f));
                g.drawFittedText (items[i], r.toNearestInt(), Justification::centred, 1, 0.7f);
            }
        }
        void mouseUp (const MouseEvent& e) override { current = jlimit (0, items.size() - 1, (int) (e.x / ((float) getWidth() / items.size()))); if (onChange) onChange (current); repaint(); }
    };
    struct CloseButton : public Button
    {
        CloseButton() : Button ("close") {}
        void paintButton (Graphics& g, bool hi, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            g.setColour (Colours::white.withAlpha (hi ? 0.12f : 0.05f)); g.fillEllipse (r);
            g.setColour (hi ? col::orange : th().text); const auto c = r.getCentre(); const float d = r.getWidth() * 0.2f;
            g.drawLine (c.x - d, c.y - d, c.x + d, c.y + d, 1.8f); g.drawLine (c.x - d, c.y + d, c.x + d, c.y - d, 1.8f);
        }
    };

    KMVocalPushProcessor& proc;
    EqGraph graph;
    EqHistory history;
    PowerButton eqPower;
    Toggle autoGain;
    Knob output;
    CloseButton closeBtn;
    Seg anaSel, rangeSel;
    TextButton bandOn { "BAND ON" }, delBtn { tr ("DELETE", "LÖSCHEN") }, soloBtn { "SOLO" };
    PowerButton resoPower; KnobEqPanel knobPanel; HeroSwitch viewSel; bool kvState = false;
    TileSelector resoModes; Slider resoAmt;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> resoAmtAtt;
    std::unique_ptr<ParameterAttachment> resoModeAtt, resoOnAtt, modeAtt;
    std::unique_ptr<TileSelector> modeTiles;
    Slider learnAmt;                  // LEARN: Stärke des Vorschlags 0..100 %
    TextButton relearnBtn { tr ("LEARN RESONANCES", "RESONANZEN LERNEN") }; HeroButton learnBtn { "LEARN" }; TextButton previewBtn { tr ("LISTEN", "VORHÖREN") }, acceptBtn { tr ("ACCEPT", "ANNEHMEN") }, rejectBtn { tr ("REJECT", "ABLEHNEN") };
    // Zuhören (Nachrichten-Thread)
    km::eq::VoiceListener resoListen, learnListen;
    int learnState = 0;               // 0 nichts, 1 hört zu, 2 Vorschlag da
    bool previewing = false;
    std::vector<float> before;        // EQ vor dem Vorschlag (für Ablehnen / A-B)
    std::vector<keq::BandParams> suggestion;
    static constexpr double kResoSec = 15.0, kLearnSec = 20.0;
    ArrowButton undoBtn { true }, redoBtn { false };
    std::unique_ptr<TileSelector> typeTiles, slopeTiles;
    std::unique_ptr<Knob> freq, gain, q, dynR, dynT;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> onAtt;
    std::unique_ptr<ParameterAttachment> typeAtt;
};

} // namespace kmeq
