// KieseMusic Vocal Mix Designer – MANUAL EQ Fenster
// Großer Analyzer-EQ: Punkte ziehen (Frequenz/Gain), Mausrad = Q, Doppelklick = neues Band / Band löschen,
// Alt + Ziehen = Band vorhören, Rechtsklick = Typ und Steilheit, Entf = Band löschen, Strg/Cmd-Klick = Gain auf 0.
#pragma once
#include <JuceHeader.h>
#include "KMGui.h"
#include "PluginProcessor.h"
#include "dsp/KMManualEq.h"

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
        p.q = val (b, "Q"); p.slope = (int) val (b, "Slope"); p.dynRange = val (b, "DynR"); p.dynThr = val (b, "DynT"); return p;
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
        for (int b = 0; b < keq::kBands; ++b)
        {
            const auto p = bandParams (b); onB[(size_t) b] = p.on;
            if (p.on) keq::designBand (p, fsr, p.gainDb, 1.0, secs[(size_t) b], ns[(size_t) b]);
        }
        const bool eqOn = proc.apvts.getRawParameterValue (pid::eqOn)->load() > 0.5f;
        const double outDb = proc.apvts.getRawParameterValue (pid::eqOut)->load();
        Path total; Path selArea;
        for (int i = 0; i <= n; ++i)
        {
            const float x = r.getX() + (float) i;
            const double f = fOf (x), w = 2.0 * MathConstants<double>::pi * f / fsr;
            double db = outDb;
            for (int b = 0; b < keq::kBands; ++b)
                if (onB[(size_t) b])
                {
                    std::complex<double> h = 1.0; for (int s = 0; s < ns[(size_t) b]; ++s) h *= secs[(size_t) b][(size_t) s].response (w);
                    const double bd = 20.0 * std::log10 (std::abs (h) + 1e-12);
                    db += bd;
                    if (b == selected) { const float y = yOf (jlimit (-range * 1.2, range * 1.2, bd)); if (i == 0) selArea.startNewSubPath (x, yOf (0)); selArea.lineTo (x, y); }
                }
            const float y = yOf (jlimit (-range * 1.15, range * 1.15, db));
            if (i == 0) total.startNewSubPath (x, y); else total.lineTo (x, y);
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

        // Punkte
        for (int b = 0; b < keq::kBands; ++b)
        {
            const auto p = bandParams (b);
            const bool used = p.on || b == selected || std::abs (p.gainDb) > 0.01f;
            if (! used) continue;
            const auto c = nodePos (b); const Colour bc = bandColour (b);
            // dynamisch: Bereich als Balken, aktuelle Zusatz-Verstärkung als Strich
            if (p.on && std::abs (p.dynRange) > 0.05f && keq::Band::hasGain (p.type))
            {
                const float y2 = yOf (p.gainDb + p.dynRange);
                g.setColour (bc.withAlpha (0.35f)); g.fillRoundedRectangle (c.x - 2.0f, jmin (c.y, y2), 4.0f, std::abs (y2 - c.y), 2.0f);
                const float yd = yOf (p.gainDb + proc.manualEqDynamicDb (b));
                g.setColour (bc); g.fillRect (c.x - 6.0f, yd - 1.0f, 12.0f, 2.0f);
            }
            const float rad = b == selected ? 9.0f : 7.5f;
            if (b == selected) { g.setColour (bc.withAlpha (0.25f)); g.fillEllipse (c.x - rad - 5, c.y - rad - 5, (rad + 5) * 2, (rad + 5) * 2); }
            if (p.on) { g.setColour (bc); g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2); }
            else      { g.setColour (Colour (0xff07080b)); g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2); g.setColour (bc.withAlpha (0.7f)); g.drawEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2, 1.5f); }
            if (b == selected) { g.setColour (Colours::white); g.drawEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2, 1.5f); }
            g.setColour (p.on ? Colour (0xff120a04) : bc); g.setFont (font (9.5f, true));
            g.drawText (String (b + 1), Rectangle<float> (c.x - rad, c.y - rad, rad * 2, rad * 2), Justification::centred);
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

    void mouseMove (const MouseEvent& e) override { const int h = bandAt (e.position); if (h != hoverBand) { hoverBand = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hoverBand = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        grabKeyboardFocus();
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
        if (dragBand >= 0) for (auto* k : { "Freq", "Gain" }) if (auto* p = par (dragBand, k)) p->endChangeGesture();
        dragBand = -1; stopSolo(); repaint();
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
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
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, b] (int r)
        {
            if (r >= 100 && r < 100 + typeNames().size()) gesture (b, "Type", [&] { setVal (b, "Type", (float) (r - 100)); });
            else if (r >= 200 && r < 200 + keq::kSlopeCount) gesture (b, "Slope", [&] { setVal (b, "Slope", (float) (r - 200)); });
            else if (r == 1) gesture (b, "On", [&] { setVal (b, "On", val (b, "On") > 0.5f ? 0.0f : 1.0f); });
            else if (r == 2) removeBand (b);
            if (onSelect) onSelect (selected);
            repaint();
        });
    }

private:
    static constexpr int kOrder = 13, kN = 1 << kOrder;   // 8192 Punkte
    static constexpr int kCols = 512;

    void startSolo (int b) { soloBand = b; updateSolo(); }
    void updateSolo()
    {
        if (soloBand < 0) return;
        const int t = (int) val (soloBand, "Type");
        proc.eqSoloHz = val (soloBand, "Freq");
        proc.eqSoloQ = (t == keq::LowCut || t == keq::HighCut || t == keq::LowShelf || t == keq::HighShelf || t == keq::Tilt) ? 0.7f : jmax (0.5f, val (soloBand, "Q"));
        proc.eqSolo = soloBand;
    }
    void stopSolo() { soloBand = -1; proc.eqSolo = -1; }

    void timerCallback() override
    {
        if (analyzerMode > 0) { readSpectrum (proc.eqPreRing(), specPre, lastPre); readSpectrum (proc.eqPostRing(), specPost, lastPost); }
        repaint();
    }
    void readSpectrum (const km::SampleRing& ring, std::array<float, kCols>& spec, uint32_t& last)
    {
        const uint32_t w = ring.writeIndex();
        const bool fresh = w != last; last = w;
        if (! fresh) { for (auto& s : spec) s = jmax (-120.0f, s - 1.5f); return; }
        for (int i = 0; i < kN; ++i) { work[(size_t) i] = ring.at (w - (uint32_t) kN + (uint32_t) i) * win[(size_t) i]; work[(size_t) (kN + i)] = 0.0f; }
        fft->performFrequencyOnlyForwardTransform (work.data());
        const double fsr = proc.eqRate(), binHz = fsr / kN;
        for (int c = 0; c < kCols; ++c)
        {
            const double f0 = 20.0 * std::pow (1000.0, (double) c / kCols), f1 = 20.0 * std::pow (1000.0, (double) (c + 1) / kCols);
            int b0 = (int) (f0 / binHz), b1 = jmax (b0 + 1, (int) (f1 / binHz) + 1);
            b0 = jlimit (1, kN / 2 - 1, b0); b1 = jlimit (b0 + 1, kN / 2, b1);
            float m = 0.0f; for (int b = b0; b < b1; ++b) m = jmax (m, work[(size_t) b]);
            const float db = 20.0f * std::log10 (m * 4.0f / kN + 1e-9f) + 4.5f * (float) std::log2 (std::sqrt (f0 * f1) / 1000.0);   // +4,5 dB/Okt. Neigung (wie man Stimmen hört)
            spec[(size_t) c] = db > spec[(size_t) c] ? db : jmax (db, spec[(size_t) c] - 1.5f);
        }
    }
    void drawAnalyzer (Graphics& g, Rectangle<float> r)
    {
        auto yA = [&] (float db) { return r.getBottom() - jlimit (0.0f, 1.0f, (db + 90.0f) / 90.0f) * r.getHeight(); };
        auto draw = [&] (const std::array<float, kCols>& s, bool filled, Colour c)
        {
            Path p; p.startNewSubPath (r.getX(), r.getBottom());
            for (int i = 0; i < kCols; ++i) p.lineTo (r.getX() + r.getWidth() * (i + 0.5f) / kCols, yA (s[(size_t) i]));
            p.lineTo (r.getRight(), r.getBottom());
            if (filled) { p.closeSubPath(); g.setGradientFill (ColourGradient (c.withAlpha (0.16f), 0, r.getY(), c.withAlpha (0.03f), 0, r.getBottom(), false)); g.fillPath (p); }
            else { g.setColour (c.withAlpha (0.35f)); g.strokePath (p, PathStrokeType (1.0f)); }
        };
        if (analyzerMode == 1 || analyzerMode == 3) draw (specPre, analyzerMode == 1, analyzerMode == 1 ? Colours::white : col::orange);
        if (analyzerMode >= 2) { draw (specPost, true, Colours::white); draw (specPost, false, Colours::white); }
    }

    KMVocalPushProcessor& proc;
    std::unique_ptr<dsp::FFT> fft;
    std::vector<float> win, work;
    std::array<float, kCols> specPre {}, specPost {};
    uint32_t lastPre = 0, lastPost = 0;
    int hoverBand = -1, dragBand = -1, soloBand = -1;
    float startF = 1000, startG = 0; Point<float> startPos;
};

//==============================================================================
// Das Fenster (liegt über dem ganzen Plugin)
class EqWindow : public Component
{
public:
    EqWindow (KMVocalPushProcessor& p) : proc (p), graph (p), eqPower (p.apvts, pid::eqOn), autoGain (p.apvts, pid::eqAuto, "AUTO GAIN"),
                                         output (p.apvts, pid::eqOut, tr ("OUTPUT", "AUSGANG"))
    {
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
        addAndMakeVisible (bandOn); addAndMakeVisible (delBtn);
        bandOn.setClickingTogglesState (true);
        delBtn.onClick = [this] { if (graph.selected >= 0) graph.removeBand (graph.selected); };
        setWantsKeyboardFocus (true);
        bindBand (-1);
        proc.setEqView (true);
    }
    ~EqWindow() override { proc.setEqView (false); proc.eqSolo = -1; }

    std::function<void()> onClose;
    void selectForShot (int b) { graph.select (b); }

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
        g.drawText (tr ("ANALYZER", "ANALYZER"), anaSel.getBounds().toFloat().translated (-70, 0).withWidth (66), Justification::centredRight);
        g.drawText (tr ("RANGE", "BEREICH"), rangeSel.getBounds().toFloat().translated (-60, 0).withWidth (56), Justification::centredRight);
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
            if (dynR != nullptr) g.drawText (tr ("DYNAMIC", "DYNAMISCH"), Rectangle<float> ((float) dynR->getX(), strip.getY(), 200, 14), Justification::centredLeft);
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
        rangeSel.setBounds (autoGain.getX() - 20 - 240, pr.getY() + 15, 240, 24);
        anaSel.setBounds (rangeSel.getX() - 70 - 280, pr.getY() + 15, 280, 24);
        graph.setBounds (pr.getX() + 16, pr.getY() + 52, pr.getWidth() - 32, pr.getHeight() - 52 - 190);
        auto s = stripArea();
        output.setBounds (s.getRight() - 84, s.getY() + 8, 84, s.getHeight() - 10);
        layoutBand();
    }
    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::escapeKey) { if (onClose) onClose(); return true; }
        return graph.keyPressed (k);
    }
    void mouseDown (const MouseEvent& e) override
    {
        if (! panel().contains (e.getPosition())) { if (onClose) onClose(); return; }
        for (int b = 0; b < keq::kBands; ++b) if (chip (b).contains (e.getPosition())) { graph.select (b); return; }
    }

private:
    Rectangle<int> panel() const { return getLocalBounds().reduced (60, 40); }
    Rectangle<int> chip (int b) const { auto s = stripArea(); return { s.getX() + (b % 4) * 74, s.getY() + 20 + (b / 4) * 40, 66, 32 }; }
    Rectangle<int> stripArea() const { auto pr = panel(); return { pr.getX() + 20, pr.getBottom() - 176, pr.getWidth() - 40, 160 }; }

    void bindBand (int b)
    {
        typeTiles.reset(); slopeTiles.reset(); freq.reset(); gain.reset(); q.reset(); dynR.reset(); dynT.reset(); onAtt.reset();
        bandOn.setVisible (b >= 0); delBtn.setVisible (b >= 0);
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
        dynR->setBounds (x, s.getY() + 18, 80, kh - 10); dynR->setVisible (hasG); dynT->setBounds (x + 80, s.getY() + 18, 80, kh - 10); dynT->setVisible (hasG);
        const int bx = output.getX() - 8 - 96;
        bandOn.setButtonText (tr ("BAND ON", "BAND AN")); bandOn.setBounds (bx, s.getY() + 40, 96, 26);
        delBtn.setBounds (bx, s.getY() + 74, 96, 26);
    }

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
    PowerButton eqPower;
    Toggle autoGain;
    Knob output;
    CloseButton closeBtn;
    Seg anaSel, rangeSel;
    TextButton bandOn { "BAND ON" }, delBtn { tr ("DELETE", "LÖSCHEN") };
    std::unique_ptr<TileSelector> typeTiles, slopeTiles;
    std::unique_ptr<Knob> freq, gain, q, dynR, dynT;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> onAtt;
    std::unique_ptr<ParameterAttachment> typeAtt;
};

} // namespace kmeq
