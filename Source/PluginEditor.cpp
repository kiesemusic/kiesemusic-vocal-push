#include "PluginEditor.h"
#include "KMScopeDraw.h"
#include "KMEqWindow.h"
#include "KMBrand.h"
#if KM_HAS_LOGO
 #include "BinaryData.h"
#endif

using namespace juce;
using namespace kmui;
using kmlang::tr;

// Unbekannte Parameter liefern 0 statt eines ungültigen Zeigers
static float param (KMVocalPushProcessor& p, const String& id)
{
    if (auto* v = p.apvts.getRawParameterValue (id)) return v->load();
    return 0.0f;
}
static const Image& kmLogo()
{
    static Image img = []
    {
       #if KM_HAS_LOGO
        return ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
       #else
        return Image();
       #endif
    }();
    return img;
}

//==============================================================================
// Header (Logo, Titel, Footer) – auf beiden Seiten gleich, Teil des gecachten Seiten-Hintergrunds
static kmbrand::Logo headerLogo() { return kmbrand::logoLayout (18.0f, 9.0f, 1.3f); }   // Schrift-Logo oben links (wie Session Director)

static void drawHeader (Graphics& g, const Image& logo, int width, int height)
{
    ignoreUnused (logo);
    const auto& t = th();
    if (! kmbrand::introActive()) kmbrand::drawLogo (g, headerLogo());   // während der Start-Animation fliegt es erst hinein
    g.setColour (t.dim.withAlpha (0.8f)); g.setFont (font (9.5f, false));
    g.drawText ("kiesemusic.de", Rectangle<int> (18, height - 24, width - 36, 24), Justification::centredRight);
    g.drawText ("KieseMusic Vocal Mix Designer v21.11", Rectangle<int> (18, height - 24, width - 36, 24), Justification::centredLeft);
}

static bool changed (float& last, float now, float eps) { if (std::abs (now - last) > eps) { last = now; return true; } return false; }

//==============================================================================
bool MainMeters::setValues (float downDb, float upDb, float netDb, float limitDb, float inPk, float outPk)
{
    down = down * 0.55f + downDb * 0.45f; up = up * 0.7f + upDb * 0.3f; net = net * 0.8f + netDb * 0.2f; lim = limitDb;
    hold = jmax (down, hold - 0.3f);
    in  = jmax (Decibels::gainToDecibels (inPk, -60.0f), in - 1.2f);
    out = jmax (Decibels::gainToDecibels (outPk, -60.0f), out - 1.2f);
    const bool c = changed (pDown, down, 0.05f) | changed (pUp, up, 0.05f) | changed (pIn, in, 0.3f) | changed (pOut, out, 0.3f) | changed (pHold, hold, 0.05f) | changed (pNet, net, 0.1f);
    return c;
}

void MainMeters::paint (Graphics& g)
{
    const auto& t = th();
    auto r = getLocalBounds().toFloat();
    auto grArea = r.removeFromLeft (r.getWidth() * 0.56f);
    r.removeFromLeft (4);
    drawScreen (g, grArea, 10.0f);
    auto a = grArea.reduced (6, 8);
    auto txt = a.removeFromBottom (30);
    auto bar = a.withSizeKeepingCentre (12.0f, a.getHeight());
    const float zeroY = bar.getY() + bar.getHeight() * 0.25f;
    const float upPx = bar.getHeight() * 0.25f / 20.0f, dnPx = bar.getHeight() * 0.75f / 40.0f;
    g.setColour (Colours::white.withAlpha (0.07f)); g.fillRoundedRectangle (bar, 3.0f);
    g.setFont (font (8.5f, false));
    for (float d : { 20.f, 10.f, 0.f, -10.f, -20.f, -30.f, -40.f })
    {
        const float yy = d >= 0 ? zeroY - d * upPx : zeroY - d * dnPx;
        g.setColour (d == 0 ? col::sDim : Colours::white.withAlpha (0.10f));
        g.fillRect (bar.getX() - 5, yy, bar.getWidth() + 10, 1.0f);
        g.setColour (col::sDim);
        g.drawText ((d > 0 ? "+" : "") + String ((int) d), Rectangle<float> (a.getX(), yy - 5, bar.getX() - a.getX() - 6, 10), Justification::centredRight);
    }
    if (up > 0.05f) { const float hgt = jmin (20.0f, up) * upPx; g.setColour (col::gold); g.fillRoundedRectangle (bar.getX() + 2, zeroY - hgt, bar.getWidth() - 4, hgt, 2.0f); }
    if (down > 0.05f)
    {
        ColourGradient gr (col::gold, 0, zeroY, col::red, 0, zeroY + 40 * dnPx, false); gr.addColour (0.4, col::orange);
        g.setGradientFill (gr); g.fillRoundedRectangle (bar.getX() + 2, zeroY, bar.getWidth() - 4, jmin (40.0f, down) * dnPx, 2.0f);
    }
    g.setColour (col::sText); g.fillRect (bar.getX() - 2, zeroY + jmin (40.0f, hold) * dnPx - 1, bar.getWidth() + 4, 2.0f);
    g.setFont (font (13.0f)); g.drawText ("-" + String (down, 1), txt.removeFromTop (16), Justification::centred);
    // NET: was nach Kompression + Make-up tatsächlich mit dem Signal passiert
    g.setColour (col::gold); g.setFont (font (9.0f, false)); g.drawText (tr ("NET ", "NETTO ") + String (net >= 0 ? "+" : "") + String (net, 1) + " dB", txt, Justification::centred);

    auto drawLvl = [&] (Rectangle<float> rr, float db, const String& name)
    {
        auto lab = rr.removeFromBottom (14);
        g.setColour (t.text.withAlpha (0.85f)); g.setFont (font (9.0f)); g.drawText (name, lab, Justification::centred);
        auto b = rr.withSizeKeepingCentre (6.0f, rr.getHeight());
        g.setColour (t.track); g.fillRoundedRectangle (b, 3.0f);
        const float tt = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setGradientFill (ColourGradient (col::red, 0, b.getY(), col::gold, 0, b.getBottom(), false));
        g.fillRoundedRectangle (b.withTop (b.getBottom() - b.getHeight() * tt), 3.0f);
    };
    auto inR = r.removeFromLeft (r.getWidth() * 0.5f);
    drawLvl (inR, in, tr ("IN", "EIN"));
    drawLvl (r, out, lim > 0.1f ? tr ("LIM", "BEGR.") : tr ("OUT", "AUSG."));
}

//==============================================================================
HarshRange::HarshRange (AudioProcessorValueTreeState& s, int numBands) : n (numBands)
{
    aLo = std::make_unique<ParameterAttachment> (*s.getParameter (pid::harshLo), [this] (float v) { lo = v; repaint(); }, nullptr);
    aHi = std::make_unique<ParameterAttachment> (*s.getParameter (pid::harshHi), [this] (float v) { hi = v; repaint(); }, nullptr);
    aLo->sendInitialUpdate(); aHi->sendInitialUpdate();
    setTooltip (tr ("Drag the handles inward: only the range in between is reduced (double-click = full range)", "Schieber nach innen ziehen: nur der Bereich dazwischen wird reduziert (Doppelklick = alles)"));
    setMouseCursor (MouseCursor::LeftRightResizeCursor);
}
Rectangle<float> HarshRange::area() const
{
    auto r = getLocalBounds().toFloat().reduced (8, 6);
    r.removeFromBottom (13); r.removeFromBottom (10);
    return r;
}
static double harshBand (float hz, int n) { return (n - 1) * std::log (jlimit (1000.0, 15000.0, (double) hz) / 1000.0) / std::log (15.0); }
float HarshRange::xFor (float hz, bool upper) const
{
    const auto a = area();
    return a.getX() + a.getWidth() * (float) ((harshBand (hz, n) + (upper ? 1.0 : 0.0)) / n);
}
float HarshRange::hzFor (float x, bool upper) const
{
    const auto a = area();
    const double b = jlimit (0.0, (double) n - 1, (double) (x - a.getX()) / a.getWidth() * n - (upper ? 1.0 : 0.0));
    return (float) (1000.0 * std::pow (15.0, std::round (b) / (n - 1)));
}
void HarshRange::paint (Graphics& g)
{
    const auto a = area();
    const float xl = xFor (lo, false), xr = xFor (hi, true);
    g.setColour (Colours::black.withAlpha (0.55f));
    if (xl > a.getX()) g.fillRect (a.withRight (xl));
    if (xr < a.getRight()) g.fillRect (a.withLeft (xr));
    auto handle = [&] (float x, bool active, float hz, bool left)
    {
        g.setColour (active ? col::gold : col::sText.withAlpha (0.85f));
        g.fillRect (x - 1.0f, a.getY(), 2.0f, a.getHeight());
        auto grip = Rectangle<float> (left ? x - 1.0f : x - 9.0f, a.getCentreY() - 12.0f, 10.0f, 24.0f);
        g.fillRoundedRectangle (grip, 3.0f);
        g.setColour (Colours::black.withAlpha (0.5f));
        for (int k = -1; k <= 1; ++k) g.fillRect (grip.getCentreX() - 2.5f, grip.getCentreY() + k * 4.0f - 0.5f, 5.0f, 1.0f);
        if (active || (left ? lo > 1001.0f : hi < 14999.0f))
        {
            const String t = hz >= 1000.0f ? String (hz / 1000.0f, 1) + "k" : String (roundToInt (hz));
            g.setFont (font (8.5f));
            g.drawText (t, Rectangle<float> (left ? x + 3.0f : x - 37.0f, a.getY() + 1.0f, 34.0f, 10.0f), left ? Justification::centredLeft : Justification::centredRight);
        }
    };
    handle (xl, drag == 0, lo, true);
    handle (xr, drag == 1, hi, false);
}
void HarshRange::mouseMove (const MouseEvent&) {}
void HarshRange::mouseDown (const MouseEvent& e)
{
    const float xl = xFor (lo, false), xr = xFor (hi, true);
    drag = std::abs (e.position.x - xl) <= std::abs (e.position.x - xr) ? 0 : 1;
    if (std::abs (xl - xr) < 4.0f) drag = e.position.x < xl ? 0 : 1;
    (drag == 0 ? aLo : aHi)->beginGesture();
    mouseDrag (e);
}
void HarshRange::mouseDrag (const MouseEvent& e)
{
    if (drag < 0) return;
    if (drag == 0) { float v = hzFor (e.position.x, false); v = jmin (v, hi); aLo->setValueAsPartOfGesture (v); }
    else           { float v = hzFor (e.position.x, true);  v = jmax (v, lo); aHi->setValueAsPartOfGesture (v); }
}
void HarshRange::mouseUp (const MouseEvent&)
{
    if (drag >= 0) (drag == 0 ? aLo : aHi)->endGesture();
    drag = -1; repaint();
}
void HarshRange::mouseDoubleClick (const MouseEvent&)
{
    aLo->setValueAsCompleteGesture (1000.0f); aHi->setValueAsCompleteGesture (15000.0f);
}

//==============================================================================
FreqRange::FreqRange (AudioProcessorValueTreeState& s, const String& loId, const String& hiId)
{
    pLo = s.getParameter (loId); pHi = s.getParameter (hiId);
    aLo = std::make_unique<ParameterAttachment> (*pLo, [this] (float v) { lo = v; repaint(); }, nullptr);
    aHi = std::make_unique<ParameterAttachment> (*pHi, [this] (float v) { hi = v; repaint(); }, nullptr);
    aLo->sendInitialUpdate(); aHi->sendInitialUpdate();
    setTooltip (tr ("Left handle = low cut, right handle = high cut of the effect (double-click = default)", "Schieber links = Hochpass, rechts = Tiefpass des Effekts (Doppelklick = Standard)"));
    setMouseCursor (MouseCursor::LeftRightResizeCursor);
}
float FreqRange::xFor (float hz) const
{
    const auto a = area();
    return a.getX() + a.getWidth() * (float) (std::log (jlimit (20.0f, 20000.0f, hz) / 20.0f) / std::log (1000.0f));
}
float FreqRange::hzFor (float x) const
{
    const auto a = area();
    return 20.0f * std::pow (1000.0f, jlimit (0.0f, 1.0f, (x - a.getX()) / a.getWidth()));
}
void FreqRange::paint (Graphics& g)
{
    const auto a = area();
    const float xl = xFor (lo), xr = xFor (hi);
    g.setColour (Colours::black.withAlpha (0.5f));
    if (xl > a.getX()) g.fillRect (a.withRight (xl));
    if (xr < a.getRight()) g.fillRect (a.withLeft (xr));
    auto handle = [&] (float x, bool active, float hz, bool left)
    {
        g.setColour (active ? col::gold : col::sText.withAlpha (0.8f));
        g.fillRect (x - 1.0f, a.getY(), 2.0f, a.getHeight());
        auto grip = Rectangle<float> (left ? x - 1.0f : x - 8.0f, a.getCentreY() - 10.0f, 9.0f, 20.0f);
        g.fillRoundedRectangle (grip, 3.0f);
        g.setColour (Colours::black.withAlpha (0.5f));
        for (int k = -1; k <= 1; ++k) g.fillRect (grip.getCentreX() - 2.0f, grip.getCentreY() + k * 4.0f - 0.5f, 4.0f, 1.0f);
        if (active)
        {
            const String t = (left ? tr ("LC ", "HP ") : tr ("HC ", "TP ")) + (hz >= 1000.0f ? String (hz / 1000.0f, 1) + "k" : String (roundToInt (hz)));
            g.setColour (col::gold); g.setFont (font (8.5f));
            g.drawText (t, Rectangle<float> (left ? x + 4.0f : x - 52.0f, a.getBottom() - 11.0f, 48.0f, 10.0f), left ? Justification::centredLeft : Justification::centredRight);
        }
    };
    handle (xl, drag == 0, lo, true);
    handle (xr, drag == 1, hi, false);
}
void FreqRange::mouseDown (const MouseEvent& e)
{
    drag = std::abs (e.position.x - xFor (lo)) <= std::abs (e.position.x - xFor (hi)) ? 0 : 1;
    (drag == 0 ? aLo : aHi)->beginGesture();
    mouseDrag (e);
}
void FreqRange::mouseDrag (const MouseEvent& e)
{
    if (drag < 0) return;
    const float hz = hzFor (e.position.x);
    if (drag == 0) aLo->setValueAsPartOfGesture (jlimit (pLo->getNormalisableRange().start, pLo->getNormalisableRange().end, jmin (hz, hi * 0.7f)));
    else           aHi->setValueAsPartOfGesture (jlimit (pHi->getNormalisableRange().start, pHi->getNormalisableRange().end, jmax (hz, lo * 1.4f)));
}
void FreqRange::mouseUp (const MouseEvent&) { if (drag >= 0) (drag == 0 ? aLo : aHi)->endGesture(); drag = -1; repaint(); }
void FreqRange::mouseDoubleClick (const MouseEvent&)
{
    aLo->setValueAsCompleteGesture (pLo->convertFrom0to1 (pLo->getDefaultValue()));
    aHi->setValueAsCompleteGesture (pHi->convertFrom0to1 (pHi->getDefaultValue()));
}


//==============================================================================
EqNodes::EqNodes (AudioProcessorValueTreeState& s, const String ids[6])
{
    for (int i = 0; i < 6; ++i)
    {
        p[(size_t) i] = s.getParameter (ids[i]);
        att[(size_t) i] = std::make_unique<ParameterAttachment> (*p[(size_t) i], [this, i] (float x) { v[(size_t) i] = x; repaint(); }, nullptr);
        att[(size_t) i]->sendInitialUpdate();
    }
    setTooltip (tr ("Reverb EQ: drag a point left/right for the frequency, up/down to boost or cut (double-click = reset)",
                    "Hall-EQ: Punkt nach links/rechts = Frequenz, nach oben/unten = lauter/leiser (Doppelklick = zurücksetzen)"));
}
float EqNodes::xFor (float hz) const { const auto a = area(); return a.getX() + a.getWidth() * (float) (std::log (jlimit (20.0f, 20000.0f, hz) / 20.0f) / std::log (1000.0f)); }
float EqNodes::hzFor (float x) const { const auto a = area(); return 20.0f * std::pow (1000.0f, jlimit (0.0f, 1.0f, (x - a.getX()) / a.getWidth())); }
float EqNodes::yFor (float db) const { const auto a = area(); return a.getCentreY() - jlimit (-15.0f, 15.0f, db) / 15.0f * a.getHeight() * 0.5f; }
float EqNodes::dbFor (float y) const { const auto a = area(); return (a.getCentreY() - y) / (a.getHeight() * 0.5f) * 15.0f; }
int EqNodes::nodeAt (Point<float> q) const
{
    int best = -1; float bd = 18.0f;
    for (int k = 0; k < 3; ++k) { const float d = nodePos (k).getDistanceFrom (q); if (d < bd) { bd = d; best = k; } }
    return best;
}
bool EqNodes::hitTest (int x, int y) { return nodeAt ({ (float) x, (float) y }) >= 0 || drag >= 0; }   // sonst Klicks an die Grafik durchlassen
double EqNodes::responseDb (double hz) const
{
    // Betragsgang der drei Filter (gleiche Formeln wie im Hall): Shelf / Glocke / Shelf
    auto shelf = [] (double f, double fc, double g, bool low)
    {
        const double r = low ? f / fc : fc / f;
        const double t = 1.0 / (1.0 + r * r * r * r);          // weicher Übergang
        return g * std::sqrt (t);
    };
    const double fm = v[2], gm = v[3];
    const double oct = std::log2 (hz / fm), bell = gm * std::exp (-oct * oct / (2.0 * 0.62 * 0.62));
    return shelf (hz, v[0], v[1], true) + bell + shelf (hz, v[4], v[5], false);
}
void EqNodes::paint (Graphics& g)
{
    const auto a = area();
    g.setColour (col::sDim.withAlpha (0.35f));
    g.drawHorizontalLine ((int) a.getCentreY(), a.getX(), a.getRight());
    Path curve, fill;
    for (int i = 0; i <= 120; ++i)
    {
        const float x = a.getX() + a.getWidth() * i / 120.0f, y = yFor ((float) responseDb (hzFor (x)));
        if (i == 0) { curve.startNewSubPath (x, y); fill.startNewSubPath (x, a.getCentreY()); }
        else curve.lineTo (x, y);
        fill.lineTo (x, y);
    }
    fill.lineTo (a.getRight(), a.getCentreY()); fill.closeSubPath();
    g.setColour (col::gold.withAlpha (0.10f)); g.fillPath (fill);
    g.setColour (col::gold.withAlpha (drag >= 0 || hover >= 0 ? 0.95f : 0.6f)); g.strokePath (curve, PathStrokeType (1.6f));
    const String names[3] = { tr ("LOW", "TIEFEN"), tr ("MID", "MITTEN"), tr ("HIGH", "HÖHEN") };
    for (int k = 0; k < 3; ++k)
    {
        const auto c = nodePos (k);
        const bool on = drag == k || hover == k;
        const float R = on ? 7.0f : 5.5f;
        g.setColour (Colours::black.withAlpha (0.55f)); g.fillEllipse (c.x - R - 1.5f, c.y - R - 1.5f, 2 * R + 3, 2 * R + 3);
        g.setColour (on ? col::gold : col::sText.withAlpha (0.9f)); g.fillEllipse (c.x - R, c.y - R, 2 * R, 2 * R);
        g.setFont (font (8.0f));
        if (on)
        {
            const float hz = v[(size_t) (2 * k)], db = v[(size_t) (2 * k + 1)];
            const String t = names[k] + "  " + (hz >= 1000.0f ? String (hz / 1000.0f, 1) + "k" : String (roundToInt (hz))) + "  " + (db > 0 ? "+" : "") + String (db, 1) + " dB";
            auto box = Rectangle<float> (c.x - 60, c.y + (c.y > a.getCentreY() ? -24.0f : 11.0f), 120, 13).constrainedWithin (a);
            g.setColour (Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (box, 3.0f);
            g.setColour (col::gold); g.drawText (t, box, Justification::centred);
        }
        else { g.setColour (col::sText.withAlpha (0.6f)); g.drawText (names[k], Rectangle<float> (c.x - 30, c.y + 8, 60, 10), Justification::centred); }
    }
}
void EqNodes::mouseMove (const MouseEvent& e) { const int h = nodeAt (e.position); if (h != hover) { hover = h; setMouseCursor (h >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor); repaint(); } }
void EqNodes::mouseExit (const MouseEvent&) { if (hover >= 0) { hover = -1; repaint(); } }
void EqNodes::mouseDown (const MouseEvent& e)
{
    drag = nodeAt (e.position);
    if (drag < 0) return;
    att[(size_t) (2 * drag)]->beginGesture(); att[(size_t) (2 * drag + 1)]->beginGesture();
}
void EqNodes::mouseDrag (const MouseEvent& e)
{
    if (drag < 0) return;
    auto* pf = p[(size_t) (2 * drag)]; auto* pg = p[(size_t) (2 * drag + 1)];
    const auto rf = pf->getNormalisableRange(), rg = pg->getNormalisableRange();
    att[(size_t) (2 * drag)]->setValueAsPartOfGesture (jlimit (rf.start, rf.end, hzFor (e.position.x)));
    float db = jlimit (rg.start, rg.end, dbFor (e.position.y));
    if (std::abs (db) < 0.6f) db = 0.0f;                    // rastet bei 0 dB ein
    att[(size_t) (2 * drag + 1)]->setValueAsPartOfGesture (db);
}
void EqNodes::mouseUp (const MouseEvent&)
{
    if (drag >= 0) { att[(size_t) (2 * drag)]->endGesture(); att[(size_t) (2 * drag + 1)]->endGesture(); }
    drag = -1; repaint();
}
void EqNodes::mouseDoubleClick (const MouseEvent& e)
{
    const int k = nodeAt (e.position);
    if (k < 0) return;
    for (int i = 2 * k; i <= 2 * k + 1; ++i) att[(size_t) i]->setValueAsCompleteGesture (p[(size_t) i]->convertFrom0to1 (p[(size_t) i]->getDefaultValue()));
}

//==============================================================================
ChoirRoll::ChoirRoll (AudioProcessorValueTreeState& s)
{
    hMidi.fill (-1.0f); hTime.fill (-1e9);
    att = std::make_unique<ParameterAttachment> (*s.getParameter (pid::cChoirNote), [this] (float v) { limitIdx = roundToInt (v); repaint(); }, nullptr);
    att->sendInitialUpdate();
    setTooltip (tr ("Drag the line: from this note up the choir sings unison instead of +12 (snaps to semitones, mouse wheel = 1 semitone, double-click = A4)", "Linie ziehen: ab diesem Ton singt der Chor unisono statt +12 (rastet auf Halbtönen, Mausrad = 1 Halbton, Doppelklick = A4)"));
    setMouseCursor (MouseCursor::UpDownResizeCursor);
}
Rectangle<float> ChoirRoll::area() const
{
    auto r = getLocalBounds().toFloat().reduced (10, 8);
    r.removeFromBottom (16);
    return r;
}
void ChoirRoll::push (float hz, float bpm)
{
    const double now = Time::getMillisecondCounterHiRes() * 0.001;
    hMidi[(size_t) hw] = hz > 40.0f ? (float) (69.0 + 12.0 * std::log2 (hz / 440.0)) : -1.0f;
    hTime[(size_t) hw] = now; hw = (hw + 1) % kHist;
    windowSec = jlimit (1.0, 16.0, 8.0 * 60.0 / jmax (30.0f, bpm));          // 2 Takte
    if (! dragging) updateRange();
    repaint();
}
void ChoirRoll::updateRange()
{
    const double now = Time::getMillisecondCounterHiRes() * 0.001;
    float mn = 1000, mx = -1000;
    for (int i = 0; i < kHist; ++i)
        if (hMidi[(size_t) i] > 0 && now - hTime[(size_t) i] < windowSec) { mn = jmin (mn, hMidi[(size_t) i]); mx = jmax (mx, hMidi[(size_t) i]); }
    const int lim = limitMidi();
    int a = jmin (lim - 3, mn < 999 ? (int) std::floor (mn) - 2 : lim - 9), b = jmax (lim + 2, mx > -999 ? (int) std::ceil (mx) + 2 : lim + 9);
    if (b - a < 18) { const int c = (a + b) / 2; a = c - 9; b = c + 9; }
    if (b - a > 36) { a = jmax (a, lim - 24); b = a + 36; }
    // nur sanft nachführen, damit das Bild nicht springt
    if (a < lo || a > lo + 4) lo = a;
    if (b > hi || b < hi - 4) hi = b;
    if (hi - lo < 18) hi = lo + 18;
}
float ChoirRoll::yForBoundary (int note) const
{
    const auto a = area(); const float lane = a.getHeight() / (float) (hi - lo + 1);
    return a.getBottom() - (note - lo) * lane;
}
int ChoirRoll::noteAt (float y) const
{
    const auto a = area(); const float lane = a.getHeight() / (float) (hi - lo + 1);
    return lo + roundToInt ((a.getBottom() - y) / lane);
}
void ChoirRoll::paint (Graphics& g)
{
    {   // eigener Bildschirm-Hintergrund (läuft im Popup)
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setGradientFill (ColourGradient (col::screen2, r.getX(), r.getY(), col::screen, r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (col::sDim); g.setFont (font (9.0f));
        g.drawText (tr ("KIDS CHOIR · LAST 2 BARS · LINE = UNISON FROM HERE", "KINDERCHOR · LETZTE 2 TAKTE · LINIE = AB HIER UNISONO"), r.reduced (10, 4).removeFromBottom (12), Justification::centredLeft);
    }
    const auto a = area();
    const float lane = a.getHeight() / (float) (hi - lo + 1);
    const int lim = limitMidi();
    Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (a.toNearestInt());
    for (int n = lo; n <= hi; ++n)
    {
        const float y = yForBoundary (n) - lane;
        const int pc = ((n % 12) + 12) % 12;
        const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        g.setColour (Colours::black.withAlpha (black ? 0.28f : 0.10f)); g.fillRect (a.getX(), y, a.getWidth(), lane);
        if (pc == 0)
        {
            g.setColour (Colours::white.withAlpha (0.18f)); g.fillRect (a.getX(), y + lane - 0.5f, a.getWidth(), 1.0f);
            g.setColour (col::sDim); g.setFont (font (8.0f));
            g.drawText (choices::noteName (n), Rectangle<float> (a.getX() + 2, y + lane - 10, 26, 10), Justification::centredLeft);
        }
    }
    // Bereich ab der Grenze leicht einfärben
    const float yl = yForBoundary (lim);
    g.setColour (col::orange.withAlpha (0.07f)); g.fillRect (a.withBottom (yl));

    // Noten der letzten 2 Takte (auf Halbtöne gerastet, wie MIDI-Blöcke)
    const double now = Time::getMillisecondCounterHiRes() * 0.001;
    auto xFor = [&] (double t) { return (float) (a.getRight() - (now - t) / windowSec * a.getWidth()); };
    int curNote = -1000; double t0 = 0, tPrev = 0;
    auto flush = [&] (double tEnd)
    {
        if (curNote < -999) return;
        const float x0 = xFor (t0), x1 = jmax (x0 + 2.0f, xFor (tEnd));
        const float y = yForBoundary (curNote) - lane;
        g.setColour ((curNote >= lim ? col::orange : col::gold).withAlpha (0.9f));
        g.fillRoundedRectangle (Rectangle<float> (x0, y + 0.5f, x1 - x0, jmax (2.0f, lane - 1.0f)), jmin (2.0f, lane * 0.4f));
    };
    for (int k = 0; k < kHist; ++k)
    {
        const int i = (hw + k) % kHist;
        const double t = hTime[(size_t) i];
        if (now - t > windowSec) continue;
        const float m = hMidi[(size_t) i];
        const int n = m > 0 ? roundToInt (m) : -1000;
        if (n != curNote || t - tPrev > 0.12) { flush (tPrev + 0.034); curNote = n; t0 = t; }
        tPrev = t;
    }
    flush (now);

    // Grenzlinie + Griff
    g.setColour (col::orange); g.fillRect (a.getX(), yl - 1.0f, a.getWidth(), 2.0f);
    auto grip = Rectangle<float> (a.getRight() - 46, yl - 8, 44, 16);
    g.fillRoundedRectangle (grip, 8.0f);
    g.setColour (Colours::black); g.setFont (font (8.5f));
    g.drawText (choices::noteName (lim), grip, Justification::centred);
    g.setColour (col::sText); g.setFont (font (8.0f, false));
    g.drawText (tr ("UNISON", "UNISONO"), Rectangle<float> (a.getRight() - 96, yl - 12, 46, 10), Justification::centredRight);
    g.drawText ("+12", Rectangle<float> (a.getRight() - 96, yl + 2, 46, 10), Justification::centredRight);
}
void ChoirRoll::setLimit (int midi, bool gesture)
{
    const int idx = jlimit (0, choices::choirNotes().size() - 1, midi - choices::choirFirstMidi);
    if (idx == limitIdx) return;
    if (gesture) att->setValueAsPartOfGesture ((float) idx); else att->setValueAsCompleteGesture ((float) idx);
}
void ChoirRoll::mouseDown (const MouseEvent& e) { dragging = true; att->beginGesture(); setLimit (noteAt (e.position.y), true); }
void ChoirRoll::mouseDrag (const MouseEvent& e) { setLimit (noteAt (e.position.y), true); }
void ChoirRoll::mouseUp (const MouseEvent&) { if (dragging) att->endGesture(); dragging = false; }
void ChoirRoll::mouseDoubleClick (const MouseEvent&) { setLimit (69, false); }
void ChoirRoll::mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) { if (w.deltaY != 0) setLimit (limitMidi() + (w.deltaY > 0 ? 1 : -1), false); }

//==============================================================================
ChainPage::ChainPage (KMVocalPushProcessor& p)
    : proc (p),
      push (p.apvts, pid::push, tr ("PUSH", "DRUCK"), 14.0f), gain (p.apvts, pid::gain, tr ("GAIN", "PEGEL")), tone (p.apvts, pid::tone, tr ("TONE", "KLANG")),
      body (p.apvts, pid::body, tr ("BODY", "FÜLLE")), mix (p.apvts, pid::mix, tr ("MIX", "ANTEIL")), limiter (p.apvts, pid::limiter, tr ("LIMITER", "BEGRENZER")), compSel (p.apvts, pid::compType, kmlang::items (choices::compTypes)),
      mainPower (p.apvts, pid::mainOn), cleanPower (p.apvts, pid::cleanOn),
      lift (p.apvts, pid::lift, tr ("LIFT", "ANHEBEN")), tame (p.apvts, pid::tame, tr ("TAME", "BÄNDIGEN")),
      deess (p.apvts, pid::deess, tr ("DE-ESSER", "S-LAUTE")), breath (p.apvts, pid::breath, tr ("BREATH", "ATMER")), deharsh (p.apvts, pid::deharsh, tr ("DE-HARSH", "SCHÄRFE")), dereverb (p.apvts, pid::dereverb, tr ("DE-REVERB", "ENTHALLUNG")),
      depop (p.apvts, pid::depop, tr ("DE-POP", "PLOPP-SCHUTZ")), denoise (p.apvts, pid::denoise, tr ("DENOISE", "ENTRAUSCHER")),
      harshRange (p.apvts, km::DeHarsh::kBands),
      satPower (p.apvts, pid::satOn), lofiPower (p.apvts, pid::lofiOn), dblPower (p.apvts, pid::dblOn),
      satTypes (p.apvts, pid::satType, kmlang::items (choices::sat), 1), lofiTypes (p.apvts, pid::lofiType, kmlang::items (choices::lofi), 1),
      satAmt (p.apvts, pid::satAmt, tr ("DRIVE", "STÄRKE")), lofiAmt (p.apvts, pid::lofiAmt, tr ("AMOUNT", "STÄRKE")), width (p.apvts, pid::width, tr ("WIDTH", "BREITE")),
      spacePower (p.apvts, pid::spaceOn), dlyOn (p.apvts, pid::dlyOn, tr ("ON", "AN")), revOn (p.apvts, pid::revOn, tr ("ON", "AN")), dlyExt (p.apvts, pid::hxDlyExt, tr ("ARA EXTENDED", "ARA ERWEITERT")), revExt (p.apvts, pid::hxRevExt, tr ("ARA EXTENDED", "ARA ERWEITERT")),
      dlyTypes (p.apvts, pid::dlyType, kmlang::items (choices::dly), 3), revTypes (p.apvts, pid::revType, kmlang::items (choices::rev), 3),
      dlyDiv (p.apvts, pid::dlyDiv, choices::div),
      dlyFb (p.apvts, pid::dlyFb, tr ("FEEDBACK", "RÜCKKOPPLUNG")), dlyMix (p.apvts, pid::dlyMix, tr ("MIX", "ANTEIL")), dlyDuck (p.apvts, pid::dlyDuck, tr ("DUCKING", "ABSENKUNG")), dlyWidth (p.apvts, pid::dlyWidth, tr ("WIDTH", "BREITE")),
      revSize (p.apvts, pid::revSize, tr ("SIZE", "GRÖSSE")), revMix (p.apvts, pid::revMix, tr ("MIX", "ANTEIL")), revDuck (p.apvts, pid::revDuck, tr ("DUCKING", "ABSENKUNG"))
{
    for (auto* c : std::initializer_list<Component*> { &push, &gain, &tone, &body, &mix, &limiter, &compSel, &meters,
                                                       &mainPower, &cleanPower, &riderScreen, &deessScreen, &breathScreen, &harshScreen, &harshRange, &dereverbScreen, &depopScreen,
                                                       &lift, &tame, &deess, &breath, &deharsh, &dereverb, &depop, &denoise,
                                                       &satPower, &lofiPower, &dblPower, &satScreen, &lofiScreen, &satTypes, &lofiTypes, &satAmt, &lofiAmt, &width,
                                                       &spacePower, &dlyOn, &revOn, &dlyExt, &revExt, &dlyScreen, &revScreen, &dlyTypes, &revTypes, &dlyDiv,
                                                       &dlyFb, &dlyMix, &dlyDuck, &dlyWidth, &revSize, &revMix, &revDuck })
        addAndMakeVisible (c);

    // EXTREME: "+" über der Prozentanzeige – PUSH reicht dann von 100 bis 200 %
    pushXBtn.setClickingTogglesState (true);
    pushXBtn.setColour (TextButton::buttonColourId, Colours::transparentBlack);
    pushXBtn.setColour (TextButton::buttonOnColourId, kmui::col::red);
    pushXBtn.setColour (TextButton::textColourOffId, kmui::th().valueDim);
    pushXBtn.setColour (TextButton::textColourOnId, Colours::white);
    pushXBtn.setTooltip (tr ("EXTREME: PUSH goes from 100 to 200 % – for really heavy compression", "EXTREM: PUSH reicht von 100 bis 200 % – für richtig starke Kompression"));
    pushXAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, pid::pushX, pushXBtn);
    addAndMakeVisible (pushXBtn);
    // LOW END+: "+" in der Mitte des BODY-Reglers – die Stimm-Engine bekommt bis zu doppelte Tiefe
    bodyXBtn.setClickingTogglesState (true);
    bodyXBtn.setColour (TextButton::buttonColourId, Colours::transparentBlack);
    bodyXBtn.setColour (TextButton::buttonOnColourId, kmui::col::red);
    bodyXBtn.setColour (TextButton::textColourOffId, kmui::th().valueDim);
    bodyXBtn.setColour (TextButton::textColourOnId, Colours::white);
    bodyXBtn.setTooltip (tr ("LOW END+: BODY goes up to 200 % – more depth and volume for thin voices, without rumble", "LOW END+: FÜLLE reicht bis 200 % – mehr Tiefe und Volumen für dünne Stimmen, ohne Rumpeln"));
    bodyXAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, pid::bodyX, bodyXBtn);
    addAndMakeVisible (bodyXBtn);
    body.slider.textFromValueFunction = [this] (double v)
    {
        if (param (proc, pid::bodyX) > 0.5f) return String (roundToInt (v) + 100) + " %";
        auto* prm = proc.apvts.getParameter (pid::body); return prm->getText (prm->convertTo0to1 ((float) v), 32);
    };
    // MANUAL EQ: Knopf unter dem Kompressor, öffnet ein großes EQ-Fenster
    eqBtn.isActive = [this]
    {
        if (param (proc, pid::eqOn) < 0.5f) return false;
        if (param (proc, pid::eqView) > 0.5f) return true;
        for (int b = 0; b < km::eq::kBands; ++b) if (param (proc, pid::eqB (b, "On")) > 0.5f) return true;
        return param (proc, pid::eqResoOn) > 0.5f;
    };
    eqBtn.setTooltip (tr ("MANUAL EQ: your own EQ – curve or knobs, dynamic/spectral bands, RESONANCES and LEARN", "MANUAL EQ: eigener EQ – Kurve oder Regler, dynamische/spektrale Bänder, RESONANZEN und LEARN"));
    eqBtn.onClick = [this] { openEq(); };
    addAndMakeVisible (eqBtn);
    push.slider.textFromValueFunction = [this] (double v) { return String (roundToInt (v) + (param (proc, pid::pushX) > 0.5f ? 100 : 0)) + " %"; };

    // DELTA-Knöpfe: kehren das Modul um – man hört NUR, was herausgefiltert wird
    {
        const String ids[5] = { pid::dDeess, pid::dBreath, pid::dDereverb, pid::dDepop, pid::dDenoise };
        for (int i = 0; i < 5; ++i)
        {
            auto& b = deltaBtn[(size_t) i];
            b.setButtonText (String::fromUTF8 ("\xce\x94"));
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonColourId, Colours::transparentBlack);
            b.setColour (TextButton::buttonOnColourId, kmui::col::orange);
            b.setColour (TextButton::textColourOffId, kmui::th().valueDim);
            b.setColour (TextButton::textColourOnId, Colours::black);
            b.setTooltip (tr ("DELTA: hear ONLY what this module removes (for checking)", "DELTA: NUR hören, was dieses Modul herausnimmt (zur Kontrolle)"));
            deltaAtt[(size_t) i] = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, ids[i], b);
            addAndMakeVisible (b);
        }
    }
    denoise.setTooltip (tr ("Removes constant background noise (hum, hiss, buzz) – no gate, breaths stay natural",
                            "Nimmt durchgehende Hintergrundgeräusche raus (Brummen, Rauschen, Surren) – kein Gate, Atmer bleiben natürlich"));

    // Info zum Kompressor-Typ: nur die 3 Schlagworte des gewählten Typs (wird in tick() aktualisiert)
    lift.setTooltip (tr ("Makes quiet syllables louder", "Macht leise Silben lauter"));               tame.setTooltip (tr ("Makes loud syllables quieter", "Macht laute Silben leiser"));
    breath.setTooltip (tr ("Breaths automatically quieter (left) or emphasized (right)", "Atmer automatisch leiser (links) oder betonen (rechts)"));
    depop.setTooltip (tr ("Smooths P/B plosives and mouth clicks automatically", "Glättet P/B-Plosive und Mundklicks automatisch"));
    deharsh.setTooltip (tr ("Removes piercing, harsh spots", "Nimmt stechende, harte Stellen raus"));    dereverb.setTooltip (tr ("Removes room sound from the recording", "Nimmt Raumklang aus der Aufnahme"));
    tone.setTooltip ("WARM - SMOOTH - NEUTRAL - PRESENCE - AIR"); body.setTooltip (tr ("+ fullness  /  - removes boxiness and boom", "+ Fuelle  /  - Boxiness und Droehnen entfernen"));
    dlyDuck.setTooltip (tr ("Ducks the delay while singing", "Drueckt das Delay runter, solange gesungen wird")); revDuck.setTooltip (tr ("Ducks the reverb while singing", "Drueckt den Hall runter, solange gesungen wird"));
    dlyWidth.setTooltip (tr ("Stereo width of the delay (50 % = normal)", "Stereobreite des Delays (50 % = normal)"));
    dlyExt.setTooltip (tr ("ARA EXTENDED: harmonic delay instead of the normal delay – settings in the HARMONIC FX tab", "ARA ERWEITERT: Harmonie-Echo statt normalem Echo – Einstellungen im Reiter HARMONIE-FX"));
    revExt.setTooltip (tr ("ARA EXTENDED: chord reverb instead of the normal reverb – settings in the HARMONIC FX tab", "ARA ERWEITERT: Akkord-Hall statt normalem Hall – Einstellungen im Reiter HARMONIE-FX"));
    // ARA EXTENDED gibt es auf der Hauptseite nicht mehr: ist das Harmonie-Delay/-Hall (HARMONIC FX) an,
    // ist das jeweilige Modul hier einfach deaktiviert – mit kurzem Hinweis an der Stelle des alten Knopfs
    dlyExt.setVisible (false); revExt.setVisible (false);
    for (auto* l : { &dlyHfxNote, &revHfxNote })
    {
        l->setJustificationType (Justification::centred);
        l->setFont (font (10.0f));
        l->setColour (Label::textColourId, kmui::col::orange);
        l->setInterceptsMouseClicks (true, false);
        addChildComponent (*l);
    }
    dlyHfxNote.setText (tr ("OFF – HARMONIC FX DELAY ACTIVE", "AUS – HARMONIC-FX-ECHO AKTIV"), dontSendNotification);
    revHfxNote.setText (tr ("OFF – HARMONIC FX REVERB ACTIVE", "AUS – HARMONIC-FX-HALL AKTIV"), dontSendNotification);
    dlyHfxNote.setTooltip (tr ("The harmonic delay in the HARMONIC FX tab replaces this delay", "Das Harmonie-Echo im Reiter HARMONIC FX ersetzt dieses Echo"));
    revHfxNote.setTooltip (tr ("The chord reverb in the HARMONIC FX tab replaces this reverb", "Der Akkord-Hall im Reiter HARMONIC FX ersetzt diesen Hall"));

    // ===== Effekt-Grafiken: echte Messverläufe (alle ~5 ms ein Punkt), pro Pixelspalte zusammengefasst =====
    using kmscope::yOf; using kmscope::tag;
    const Colour faint = Colours::white.withAlpha (0.16f);

    // INPUT RIDER: Silbenpegel (grau), Pegel nach dem Rider (gold), Ziel (gestrichelt), unten die Korrektur (+ gold / - rot)
    riderScreen.drawVisual = [this, faint] (Graphics& g, Rectangle<float> r)
    {
        auto strip = r.removeFromBottom (16.0f); r.removeFromBottom (2.0f);
        float ref = chainH.ago (0).riderRef; if (ref < -90.0f) ref = -30.0f;
        refShown += 0.15f * (ref - refShown);
        const float lo = refShown - 30.0f, hi = refShown + 12.0f;
        kmscope::hGrid (g, r, lo, hi, 6.0f);
        Path raw, out; bool started = false;
        RectangleList<float> lifts, tames;          // alle Balken gesammelt und auf einmal gezeichnet (spart Rechenzeit)
        raw.startNewSubPath (r.getX(), r.getBottom());
        const float sMid = strip.getCentreY();
        g.setColour (Colours::white.withAlpha (0.06f)); g.fillRect (strip.getX(), sMid, strip.getWidth(), 1.0f);
        kmscope::columns (r, 4.0, 1.0f, [&] (float x, int k0, int k1)
        {
            float mx = -100.0f, mo = -100.0f, gsum = 0.0f;
            for (int k = k0; k < k1; ++k) { const auto& f = chainH.ago (k); mx = jmax (mx, f.riderLvl); mo = jmax (mo, f.riderLvl + f.riderGain); gsum += f.riderGain; }
            raw.lineTo (x, yOf (r, mx, lo, hi));
            const float yo = yOf (r, mo, lo, hi);
            if (! started) { out.startNewSubPath (x, yo); started = true; } else out.lineTo (x, yo);
            const float gm = gsum / (float) (k1 - k0), hgt = jlimit (0.0f, 1.0f, std::abs (gm) / 12.0f) * strip.getHeight() * 0.5f;
            if (hgt > 0.3f) (gm > 0 ? lifts : tames).addWithoutMerging ({ x - 0.5f, gm > 0 ? sMid - hgt : sMid + 1.0f, 1.0f, hgt });
        });
        g.setColour (col::gold); g.fillRectList (lifts); g.setColour (col::red); g.fillRectList (tames);
        raw.lineTo (r.getRight(), r.getBottom()); raw.closeSubPath();
        g.setColour (faint); g.fillPath (raw);
        g.setColour (col::gold); g.strokePath (out, PathStrokeType (1.3f));
        const float yRef = std::round (yOf (r, refShown, lo, hi));
        kmscope::dashedH (g, r.getX(), r.getRight(), yRef, Colours::white.withAlpha (0.55f));
        kmscope::tagBg (g, Rectangle<float> (r.getX(), yRef - 10.0f, 60.0f, 9.0f), tr ("TARGET", "ZIEL"), Justification::centredLeft, Colours::white.withAlpha (0.55f), 7.5f);
        kmscope::tagBg (g, strip.withHeight (8.0f), tr ("LIFT", "ANHEBEN"), Justification::centredLeft, col::gold.withAlpha (0.95f), 7.0f);
        kmscope::tagBg (g, strip.withTrimmedTop (8.0f), tr ("TAME", "BÄNDIGEN"), Justification::centredLeft, col::red.brighter (0.5f), 7.0f);
        const float cur = chainH.ago (0).riderGain;
        tag (g, r.withHeight (10.0f), (cur >= 0 ? "+" : "") + String (cur, 1) + " dB", Justification::topRight, col::sText, 9.0f, true);
    };

    // DE-ESSER: Pegel im S-Bereich, Schwelle, jede Absenkung als rote Spitze von oben
    deessScreen.drawVisual = [this, faint] (Graphics& g, Rectangle<float> r)
    {
        const float amt = param (proc, pid::deess) / 100.0f;
        auto plot = r.withTrimmedTop (11.0f);
        const float lo = -72.0f, hi = -6.0f;
        kmscope::hGrid (g, plot, lo, hi, 12.0f);
        Path sib; sib.startNewSubPath (plot.getX(), plot.getBottom());
        RectangleList<float> grs;
        float worst = 0.0f;
        kmscope::columns (plot, 3.0, 1.0f, [&] (float x, int k0, int k1)
        {
            float s = -100.0f, gr = 0.0f;
            for (int k = k0; k < k1; ++k) { const auto& f = chainH.ago (k); s = jmax (s, f.sibDb); gr = jmax (gr, f.deessGr); }
            sib.lineTo (x, yOf (plot, s, lo, hi));
            if (gr > 0.05f) grs.addWithoutMerging ({ x - 0.5f, plot.getY(), 1.0f, jlimit (0.0f, 1.0f, gr / 18.0f) * plot.getHeight() * 0.8f });
            worst = jmax (worst, gr);
        });
        sib.lineTo (plot.getRight(), plot.getBottom()); sib.closeSubPath();
        g.setColour (faint); g.fillPath (sib);
        g.setColour (col::red.withAlpha (0.85f)); g.fillRectList (grs);
        if (amt > 0.001f)
        {
            const float yT = std::round (yOf (plot, (float) km::DeEsser::thresholdDb (amt), lo, hi));
            kmscope::dashedH (g, plot.getX(), plot.getRight(), yT, col::orange.withAlpha (0.9f));
            kmscope::tagBg (g, Rectangle<float> (plot.getX(), yT + 1.0f, 70.0f, 9.0f), tr ("THRESHOLD", "SCHWELLE"), Justification::centredLeft, col::orange.withAlpha (0.85f), 7.0f);
        }
        tag (g, r.withHeight (10.0f), tr ("S-LEVEL", "S-PEGEL"), Justification::topLeft, col::sDim, 7.5f);
        float now = 0.0f; for (int k = 0; k < 100; ++k) now = jmax (now, chainH.ago (k).deessGr);   // stärkste Absenkung der letzten halben Sekunde
        tag (g, r.withHeight (10.0f), "-" + String (now, 1) + " dB", Justification::topRight, now > 0.1f ? col::sText : col::sDim, 9.0f, true);
        ignoreUnused (worst);
    };

    // BREATH: Pegel vorher (blass) und nachher, erkannte Atmer orange
    breathScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const float b = param (proc, pid::breath);
        const float cur = chainH.ago (0).breathGr;
        tag (g, r.withHeight (10.0f), std::abs (b) < 0.5f ? String (tr ("DETECT", "ERKENNUNG")) : (String (cur >= 0 ? "+" : "") + String (cur, 1) + " dB"), Justification::topRight, col::sText, 8.5f, true);
        int nBreath = 0;
        r = r.withTrimmedTop (12.0f);
        const float lo = -66.0f, hi = 0.0f;
        bool prev = false;
        RectangleList<float> before_, after_, breath_;
        kmscope::columns (r, 4.0, 2.0f, [&] (float x, int k0, int k1)
        {
            float before = -100.0f, after = -100.0f, bk = 0.0f;
            for (int k = k0; k < k1; ++k) { const auto& f = chainH.ago (k); before = jmax (before, f.inDb); after = jmax (after, f.inDb + f.breathGr); bk = jmax (bk, f.breathK); }
            const float y0 = yOf (r, before, lo, hi), y1 = yOf (r, after, lo, hi);
            const bool br = bk > 0.5f;
            if (br && ! prev) ++nBreath;
            prev = br;
            before_.addWithoutMerging ({ x - 0.7f, y0, 1.4f, r.getBottom() - y0 });
            (br ? breath_ : after_).addWithoutMerging ({ x - 0.7f, y1, 1.4f, r.getBottom() - y1 });
        });
        g.setColour (Colours::white.withAlpha (0.10f)); g.fillRectList (before_);
        g.setColour (Colours::white.withAlpha (0.30f)); g.fillRectList (after_);
        g.setColour (col::orange.withAlpha (0.9f)); g.fillRectList (breath_);
        tag (g, Rectangle<float> (r.getX(), r.getY() - 12.0f, 90.0f, 10.0f), String (nBreath) + tr (" breaths", " Atmer"), Justification::centredLeft, col::orange.withAlpha (0.9f), 7.5f);
    };

    // DE-POP: jeder Plopp als rote Absenkung von oben, jeder Klick als orange Markierung
    depopScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        auto t = r.withTrimmedTop (11.0f);
        int pops = 0, clicks = 0; bool pp = false, pc = false;
        RectangleList<float> env_, pop_, clk_;
        kmscope::columns (t, 3.0, 1.0f, [&] (float x, int k0, int k1)
        {
            float lv = -100.0f, pop = 0.0f, clk = 0.0f;
            for (int k = k0; k < k1; ++k) { const auto& f = chainH.ago (k); lv = jmax (lv, f.inDb); pop = jmin (pop, f.popGr); clk = jmax (clk, f.click); }
            const float y = yOf (t, lv, -60.0f, 0.0f);
            env_.addWithoutMerging ({ x - 0.5f, y, 1.0f, t.getBottom() - y });
            const bool isPop = pop < -0.5f, isClk = clk > 0.6f;
            if (isPop) pop_.addWithoutMerging ({ x - 0.5f, t.getY(), 1.0f, jlimit (0.0f, 1.0f, -pop / 22.0f) * t.getHeight() });
            if (isClk && ! pc) clk_.addWithoutMerging ({ x - 0.75f, t.getY(), 1.5f, t.getHeight() });
            if (isPop && ! pp) ++pops;
            if (isClk && ! pc) ++clicks;
            pp = isPop; pc = isClk;
        });
        g.setColour (Colours::white.withAlpha (0.12f)); g.fillRectList (env_);
        g.setColour (col::red.withAlpha (0.9f)); g.fillRectList (pop_);
        g.setColour (col::orange); g.fillRectList (clk_);
        tag (g, r.withHeight (10.0f), tr ("POP  ", "PLOPP  ") + String (pops), Justification::topLeft, col::red.brighter (0.4f), 8.0f);
        tag (g, r.withHeight (10.0f), String (clicks) + tr ("  CLICK", "  KLICK"), Justification::topRight, col::orange, 8.0f);
    };

    // DE-HARSH: Spektrum 1–15 kHz (40 Bänder) und darüber die Absenkung je Frequenz
    harshScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        auto lab = r.removeFromBottom (10.0f);
        const int n = (int) harsh.size();
        const double fLo = 1000.0, fHi = 15000.0;
        float top = -100.0f; for (int i = 0; i < n; ++i) top = jmax (top, harshL[(size_t) i]);
        const float hi = top + 3.0f, lo = hi - 42.0f;
        kmscope::hGrid (g, r, lo, hi, 12.0f);
        for (double f : { 2000.0, 4000.0, 8000.0 }) { g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (std::round (kmscope::xOfHz (r, f, fLo, fHi)), r.getY(), 1.0f, r.getHeight()); }
        auto xb = [&] (int i) { return kmscope::xOfHz (r, km::DeHarsh::bandFreq (i, 48000.0), fLo, fHi); };
        Path spec; spec.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i < n; ++i) spec.lineTo (xb (i), yOf (r, harshL[(size_t) i], lo, hi));
        spec.lineTo (r.getRight(), r.getBottom()); spec.closeSubPath();
        g.setColour (Colours::white.withAlpha (0.10f)); g.fillPath (spec);
        Path specLine; for (int i = 0; i < n; ++i) { const Point<float> p (xb (i), yOf (r, harshL[(size_t) i], lo, hi)); if (i == 0) specLine.startNewSubPath (p); else specLine.lineTo (p); }
        g.setColour (Colours::white.withAlpha (0.45f)); g.strokePath (specLine, PathStrokeType (1.0f));
        // Absenkung je Band (von oben), schmal wie die Kerbfilter
        int worstB = -1; float worst = 0.0f;
        Path cut; cut.startNewSubPath (r.getX(), r.getY());
        for (int i = 0; i < n; ++i)
        {
            const float v = jmin (1.0f, harsh[(size_t) i] / 18.0f), x = xb (i);
            if (v > 0.01f) { g.setColour (brand (0.3f + 0.7f * v).withAlpha (0.85f)); g.fillRoundedRectangle (x - 1.5f, r.getY(), 3.0f, r.getHeight() * v, 1.0f); }
            cut.lineTo (x, r.getY() + r.getHeight() * v);
            if (harsh[(size_t) i] > worst) { worst = harsh[(size_t) i]; worstB = i; }
        }
        cut.lineTo (r.getRight(), r.getY());
        g.setColour (col::gold.withAlpha (0.9f)); g.strokePath (cut, PathStrokeType (1.1f));
        if (worstB >= 0 && worst > 0.3f)
            tag (g, r.withHeight (10.0f).translated (0, r.getHeight() - 11.0f).reduced (14.0f, 0), "-" + String (worst, 1) + " dB  @ " + kmscope::hzText (km::DeHarsh::bandFreq (worstB, 48000.0)) + "Hz", Justification::centred, col::sText, 8.0f, true);
        for (double f : { 1000.0, 2000.0, 4000.0, 8000.0, 15000.0 })
        {
            const float x = kmscope::xOfHz (lab, f, fLo, fHi);
            tag (g, Rectangle<float> (jlimit (lab.getX(), lab.getRight() - 24.0f, x - 12.0f), lab.getY(), 24.0f, lab.getHeight()), kmscope::hzText (f),
                 f <= fLo ? Justification::centredLeft : (f >= fHi ? Justification::centredRight : Justification::centred), col::sDim, 8.0f);
        }
    };

    // DE-REVERB: echte Hüllkurve vorher (grau) und nachher (Marke) – der Abstand ist der entfernte Raum
    dereverbScreen.drawVisual = [this, faint] (Graphics& g, Rectangle<float> r)
    {
        const float lo = -60.0f, hi = 0.0f;
        Path a, b; a.startNewSubPath (r.getX(), r.getBottom()); b.startNewSubPath (r.getX(), r.getBottom());
        kmscope::columns (r, 2.5, 1.0f, [&] (float x, int k0, int k1)
        {
            float vi = -100.0f, vo = -100.0f;
            for (int k = k0; k < k1; ++k) { const auto& f = chainH.ago (k); vi = jmax (vi, f.drIn); vo = jmax (vo, f.drOut); }
            a.lineTo (x, yOf (r, vi, lo, hi)); b.lineTo (x, yOf (r, vo, lo, hi));
        });
        a.lineTo (r.getRight(), r.getBottom()); a.closeSubPath(); b.lineTo (r.getRight(), r.getBottom()); b.closeSubPath();
        g.setColour (faint); g.fillPath (a);
        g.setGradientFill (ColourGradient (col::gold, r.getX(), r.getY(), col::red, r.getRight(), r.getBottom(), false)); g.fillPath (b);
        const float red = chainH.ago (0).drRed;
        tag (g, r.withHeight (10.0f), "-" + String (red, 1) + " dB", Justification::topRight, red > 0.1f ? col::sText : col::sDim, 8.5f, true);
    };

    // SÄTTIGUNG: exakte Kennlinie; der Bereich, in dem das Signal gerade arbeitet, leuchtet (Punkt = Spitze)
    satScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const int type = choices::satTypeToDsp ((int) param (proc, pid::satType));
        const float amt = param (proc, pid::satAmt) / 100.0f;
        auto box = r.withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight() * 1.6f), r.getHeight());
        g.setColour (Colours::white.withAlpha (0.07f));
        g.fillRect (box.getX(), box.getCentreY(), box.getWidth(), 1.0f); g.fillRect (box.getCentreX(), box.getY(), 1.0f, box.getHeight());
        { Path d; d.startNewSubPath (box.getX(), box.getBottom() - box.getHeight() * 0.05f); d.lineTo (box.getRight(), box.getY() + box.getHeight() * 0.05f);
          float dl[] = { 2.0f, 3.0f }; Path dd; PathStrokeType (0.8f).createDashedStroke (dd, d, dl, 2); g.setColour (Colours::white.withAlpha (0.12f)); g.fillPath (dd); }
        auto pt = [&] (double x) { const double y = km::Saturator::curve (type, x, amt);
                                   return Point<float> (box.getCentreX() + (float) x * box.getWidth() * 0.5f, box.getCentreY() - (float) jlimit (-1.0, 1.0, y) * box.getHeight() * 0.45f); };
        Path all, act;
        const float pk = jlimit (0.0f, 1.0f, satPk);
        for (int i = 0; i <= 120; ++i) { const double x = -1.0 + 2.0 * i / 120.0; if (i == 0) all.startNewSubPath (pt (x)); else all.lineTo (pt (x)); }
        for (int i = 0; i <= 60; ++i) { const double x = -pk + 2.0 * pk * i / 60.0; if (i == 0) act.startNewSubPath (pt (x)); else act.lineTo (pt (x)); }
        g.setColour (Colours::white.withAlpha (0.30f)); g.strokePath (all, PathStrokeType (1.2f));
        if (pk > 0.01f)
        {
            g.setColour (brand (0.25f + 0.75f * amt)); g.strokePath (act, PathStrokeType (2.4f, PathStrokeType::curved, PathStrokeType::rounded));
            for (float s : { -pk, pk }) { const auto p = pt (s); g.setColour (col::orange.withAlpha (0.35f)); g.fillEllipse (p.x - 5, p.y - 5, 10, 10); g.setColour (Colours::white); g.fillEllipse (p.x - 2.2f, p.y - 2.2f, 4.4f, 4.4f); }
        }
        tag (g, box.withHeight (9.0f), "OUT", Justification::topLeft, col::sDim, 7.0f);
        tag (g, box.withTrimmedTop (box.getHeight() - 9.0f).withTrimmedRight (2.0f), "IN  " + (pk > 0.01f ? String (Decibels::gainToDecibels (pk, -60.0f), 1) + " dB" : String ("-")), Justification::bottomRight, pk > 0.01f ? col::sText : col::sDim, 7.0f, pk > 0.01f);
    };

    // LOFI: echter Frequenzgang des gewählten Filters (Linie) und mit AMOUNT gemischt (Fläche)
    lofiScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const int type = jlimit (0, 3, (int) param (proc, pid::lofiType)) + 1;
        const double a = param (proc, pid::lofiAmt) / 100.0;
        auto lab = r.removeFromBottom (9.0f);
        const double fLo = 80.0, fHi = 12000.0; const float lo = -36.0f, hi = 12.0f;
        kmscope::hGrid (g, r, lo, hi, 12.0f);
        g.setColour (Colours::white.withAlpha (0.10f)); g.fillRect (r.getX(), std::round (yOf (r, 0.0f, lo, hi)), r.getWidth(), 1.0f);
        Path line, area; area.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i <= 96; ++i)
        {
            const double f = fLo * std::pow (fHi / fLo, i / 96.0);
            const auto h = km::Lofi::bandResponse (type, f);
            const float dbF = (float) (20.0 * std::log10 (std::abs (h) + 1.0e-9));
            const float dbM = (float) (20.0 * std::log10 (std::abs ((1.0 - a) + a * h) + 1.0e-9));
            const float x = kmscope::xOfHz (r, f, fLo, fHi);
            if (i == 0) line.startNewSubPath (x, yOf (r, dbF, lo, hi)); else line.lineTo (x, yOf (r, dbF, lo, hi));
            area.lineTo (x, yOf (r, dbM, lo, hi));
        }
        area.lineTo (r.getRight(), r.getBottom()); area.closeSubPath();
        const float live = jlimit (0.0f, 1.0f, lofiV * 8.0f);
        g.setGradientFill (ColourGradient (col::gold.withAlpha (0.45f + 0.45f * live), r.getX(), r.getY(), col::red.withAlpha (0.25f), r.getX(), r.getBottom(), false));
        g.fillPath (area);
        g.setColour (col::gold); g.strokePath (line, PathStrokeType (1.2f));
        static const int hpHz[] = { 0, 450, 300, 500, 650 }, lpHz[] = { 0, 3000, 4500, 2200, 2600 };
        tag (g, r.withHeight (9.0f), kmscope::hzText (hpHz[type]) + " - " + kmscope::hzText (lpHz[type]) + " Hz", Justification::topRight, col::sText, 7.5f, true);
        for (double f : { 100.0, 1000.0, 10000.0 })
            tag (g, Rectangle<float> (kmscope::xOfHz (lab, f, fLo, fHi) - 12.0f, lab.getY(), 24.0f, lab.getHeight()), kmscope::hzText (f), Justification::centred, col::sDim, 7.0f);
    };

    // DELAY: jede Wiederholung an ihrer echten Zeit, Höhe = echter Pegel (dB), hell = nach dem Ducking; L oben, R unten
    dlyScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const int type = (int) param (proc, pid::dlyType);
        const double bpm = proc.meters.bpm.load();
        const double secs = km::TempoDelay::delaySeconds (type, (int) param (proc, pid::dlyDiv), bpm);
        const double fbG = km::TempoDelay::feedbackGain (type, param (proc, pid::dlyFb) / 100.0);
        const float duck = spaceH.ago (0).dlyDuck;
        tag (g, r.withHeight (10.0f), String (bpm, 0) + " BPM", Justification::topRight, col::sDim, 8.0f);
        if (duck > 0.5f) tag (g, r.withHeight (10.0f), tr ("DUCK -", "ABSENK. -") + String (duck, 0) + " dB", Justification::topLeft, col::orange, 8.0f);
        auto meter = r.removeFromRight (4.0f); r.removeFromRight (4.0f);
        auto lab = r.removeFromBottom (9.0f);
        auto plot = r.withTrimmedTop (12.0f);
        auto lr = plot.removeFromLeft (9.0f);
        // Wiederholungen bis -48 dB (höchstens 12)
        int taps = 1; { double a = 1.0; while (taps < 12 && (a *= std::abs (fbG)) > 0.004) ++taps; }
        const double win = (taps + 0.6) * secs + (type == km::TempoDelay::Wide ? 0.018 : 0.0);
        const float cy = plot.getCentreY(), half = plot.getHeight() * 0.5f - 1.0f;
        g.setColour (Colours::white.withAlpha (0.08f)); g.fillRect (plot.getX(), cy, plot.getWidth(), 1.0f);
        g.setColour (Colours::white.withAlpha (0.35f)); g.fillRect (plot.getX(), plot.getY(), 1.5f, plot.getHeight());   // Original (Zeit 0)
        auto hOf = [&] (double lin) { const float db = (float) (20.0 * std::log10 (lin + 1.0e-9)); return jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f) * half; };
        const double dg = Decibels::decibelsToGain (-duck);
        for (int k = 0; k < taps; ++k)
        {
            const double amp = std::pow (std::abs (fbG), k);
            const bool left = type != km::TempoDelay::PingPong || k % 2 == 0, right = type != km::TempoDelay::PingPong || k % 2 == 1;
            const Colour c = brand ((float) k / (float) jmax (1, taps - 1));
            auto bar = [&] (double t, bool up)
            {
                const float x = plot.getX() + (float) (t / win) * plot.getWidth();
                const float hFull = hOf (amp), hDuck = hOf (amp * dg);
                g.setColour (c.withAlpha (0.25f)); g.fillRect (x - 1.5f, up ? cy - hFull : cy + 1.0f, 3.0f, hFull);
                g.setColour (c); g.fillRect (x - 1.5f, up ? cy - hDuck : cy + 1.0f, 3.0f, hDuck);
            };
            const double t = (k + 1) * secs;
            if (left) bar (t, true);
            if (right) bar (t + (type == km::TempoDelay::Wide ? 0.018 : 0.0), false);
        }
        tag (g, lr, "L", Justification::topLeft, col::sDim, 7.0f);
        tag (g, lr, "R", Justification::bottomLeft, col::sDim, 7.0f);
        const float x1 = plot.getX() + (float) (secs / win) * plot.getWidth();
        tag (g, Rectangle<float> (x1 - 30.0f, lab.getY(), 60.0f, lab.getHeight()), String (roundToInt (secs * 1000.0)) + " ms", Justification::centred, col::sText, 7.5f, true);
        tag (g, lab, (type == km::TempoDelay::Slapback ? String ("SLAP") : choices::div[(int) param (proc, pid::dlyDiv)]) + "  ·  " + String (win, 1) + " s", Justification::centredRight, col::sDim, 7.0f);
        // live: Echo-Pegel
        const float wet = spaceH.ago (0).dlyWet;
        g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (meter, 2.0f);
        const float mh = jlimit (0.0f, 1.0f, (wet + 60.0f) / 60.0f) * meter.getHeight();
        g.setGradientFill (ColourGradient (col::red, 0, meter.getY(), col::gold, 0, meter.getBottom(), false)); g.fillRoundedRectangle (meter.withTop (meter.getBottom() - mh), 2.0f);
    };

    // REVERB: echter Ausklang (RT60 aus Typ und SIZE), Vorverzögerung, Zeitachse in Sekunden, rechts der Hall-Pegel live
    revScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const int type = jlimit (0, 4, (int) param (proc, pid::revType));
        const double rt = km::FdnReverb::rt60For (type, param (proc, pid::revSize) / 100.0), pre = km::FdnReverb::preDelayMsFor (type) * 0.001;
        const float duck = spaceH.ago (0).revDuck;
        if (duck > 0.5f) tag (g, r.withHeight (10.0f), tr ("DUCK -", "ABSENK. -") + String (duck, 0) + " dB", Justification::topRight, col::orange, 8.0f);
        auto meter = r.removeFromRight (4.0f); r.removeFromRight (4.0f);
        auto lab = r.removeFromBottom (9.0f);
        auto plot = r.withTrimmedTop (4.0f);
        const double win = pre + rt * 1.08;
        const float lo = -60.0f, hi = 0.0f;
        kmscope::hGrid (g, plot, lo, hi, 20.0f);
        const float dDb = (float) -Decibels::gainToDecibels (Decibels::decibelsToGain (-duck));
        Path p; p.startNewSubPath (plot.getX(), plot.getBottom());
        for (int i = 0; i <= 120; ++i)
        {
            const double t = win * i / 120.0;
            float db = -100.0f;
            if (t >= pre) { const double u = t - pre; db = (float) (u < 0.012 ? -18.0 * (1.0 - u / 0.012) : -60.0 * (u - 0.012) / rt) - dDb; }
            p.lineTo (plot.getX() + plot.getWidth() * (float) (t / win), yOf (plot, db, lo, hi));
        }
        p.lineTo (plot.getRight(), plot.getBottom()); p.closeSubPath();
        g.setGradientFill (ColourGradient (col::gold.withAlpha (0.9f), plot.getX(), plot.getY(), col::red.withAlpha (0.3f), plot.getRight(), plot.getBottom(), false));
        g.fillPath (p);
        const float xPre = plot.getX() + plot.getWidth() * (float) (pre / win), xRt = plot.getX() + plot.getWidth() * (float) ((pre + rt) / win);
        if (pre > 0.0005) { g.setColour (Colours::white.withAlpha (0.4f)); g.fillRect (xPre, plot.getY(), 1.0f, plot.getHeight()); }
        g.setColour (Colours::white.withAlpha (0.25f)); g.fillRect (xRt, plot.getY(), 1.0f, plot.getHeight());
        tag (g, lab, pre > 0.0005 ? "PRE " + String (roundToInt (pre * 1000.0)) + " ms" : String ("PRE 0"), Justification::centredLeft, col::sDim, 7.0f);
        tag (g, Rectangle<float> (xRt - 50.0f, lab.getY(), 50.0f, lab.getHeight()), "RT60 " + String (rt, rt < 1.0 ? 2 : 1) + " s", Justification::centredRight, col::sText, 7.5f, true);
        const float wet = spaceH.ago (0).revWet;
        g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (meter, 2.0f);
        const float mh = jlimit (0.0f, 1.0f, (wet + 60.0f) / 60.0f) * meter.getHeight();
        g.setGradientFill (ColourGradient (col::red, 0, meter.getY(), col::gold, 0, meter.getBottom(), false)); g.fillRoundedRectangle (meter.withTop (meter.getBottom() - mh), 2.0f);
    };
}

void ChainPage::dim (std::initializer_list<Component*> cs, bool on)
{
    for (auto* c : cs) { const float a = on ? 1.0f : 0.4f; if (std::abs (c->getAlpha() - a) > 0.01f) c->setAlpha (a); }
}

void ChainPage::renderStatic (Graphics& g)
{
    drawBackground (g, getLocalBounds().toFloat());
    drawHeader (g, kmLogo(), getWidth(), getHeight());
    drawSectionLabel (g, Rectangle<float> ((float) cardMain.getX(), 70, (float) cardMain.getWidth(), 16), tr ("MAIN", "HAUPT"));
    drawSectionLabel (g, Rectangle<float> ((float) cardDyn.getX(), 70, (float) (cardRes.getRight() - cardDyn.getX()), 16), tr ("CLEAN UP", "AUFRÄUMEN"));
    drawSectionLabel (g, Rectangle<float> ((float) cardColor.getX(), 70, (float) cardColor.getWidth(), 16), tr ("COLOR", "FARBE"));
    drawSectionLabel (g, Rectangle<float> ((float) cardDly.getX(), 70, (float) (cardRev.getRight() - cardDly.getX()), 16), tr ("SPACE", "RAUM"));

    drawGlassCard (g, cardMain.toFloat(), "01", tr ("COMPRESSOR", "KOMPRESSOR"));
    drawGlassCard (g, cardDyn.toFloat(), "02", tr ("DYNAMICS", "DYNAMIK"));
    drawGlassCard (g, cardRes.toFloat(), "03", tr ("REPAIR", "REPARATUR"));
    drawGlassCard (g, cardColor.toFloat(), "04", "");
    drawGlassCard (g, cardDly.toFloat(), "05", tr ("DELAY", "ECHO"));
    drawGlassCard (g, cardRev.toFloat(), "06", tr ("REVERB", "HALL"));
    drawSubBox (g, boxSat.toFloat(), tr ("SATURATION", "SÄTTIGUNG"));
    drawSubBox (g, boxLofi.toFloat(), tr ("LOFI", "VERFREMDUNG"));
    drawSubBox (g, boxDbl.toFloat(), tr ("DOUBLER", "VERDOPPLER"));

}

void ChainPage::paint (Graphics& g)
{
    cache.draw (g, *this, [this] (Graphics& ig) { renderStatic (ig); });
}

void ChainPage::resized()
{
    cache.invalidate();
    const int top = 96, h = getHeight() - top - 30;
    cardMain  = { 16, top, 300, h };
    cardDyn   = { 330, top, 190, h };
    cardRes   = { 530, top, 190, h };
    cardColor = { 734, top, 220, h };
    cardDly   = { 968, top, 203, h };
    cardRev   = { 1181, top, 203, h };

    mainPower.setBounds (cardMain.getX() + 4, 66, 24, 24);
    cleanPower.setBounds (cardDyn.getX() + 4, 66, 24, 24);
    spacePower.setBounds (cardDly.getX() + 4, 66, 24, 24);

    // MAIN
    { const auto& c = cardMain;
      limiter.setBounds (c.getRight() - 86, c.getY() + 12, 72, 22);
      compSel.setBounds (c.getX() + 14, c.getY() + 42, c.getWidth() - 28, 22);
      push.setBounds (c.getX() + (c.getWidth() - 204) / 2, c.getY() + 68, 204, 198);
      pushXBtn.setBounds (push.getX() + 102 - 13, push.getY() + 49 - 13, 26, 26);
      eqBtn.setBounds (c.getX() + 16, push.getBottom() + 6, c.getWidth() - 32, 40);           // groß unter dem Kompressor-Regler
      auto lower = Rectangle<int> (c.getX() + 12, c.getY() + 320, c.getWidth() - 24, c.getHeight() - 332);
      meters.setBounds (lower.removeFromRight (100));
      const int kw = lower.getWidth() / 2, kh = lower.getHeight() / 2;
      gain.setBounds (lower.getX(), lower.getY(), kw, kh); tone.setBounds (lower.getX() + kw, lower.getY(), kw, kh);
      body.setBounds (lower.getX(), lower.getY() + kh, kw, kh); mix.setBounds (lower.getX() + kw, lower.getY() + kh, kw, kh);
      {   // "+" in der Mitte des BODY-Rings, über dem Wert (gleiche Rechnung wie der Ring im LookAndFeel)
          const float sh = (float) kh - 10.5f - 2.0f, R = jmin ((float) kw, sh) * 0.5f - 6.0f, ir = R * 0.70f;
          const float cx = body.getX() + kw * 0.5f, cy = body.getY() + sh * 0.5f, bs = jlimit (14.0f, 22.0f, ir * 0.62f);
          bodyXBtn.setBounds (Rectangle<float> (bs, bs).withCentre ({ cx, cy - ir * 0.56f }).toNearestInt());
      } }
    // DYNAMICS: Rider (2 Knobs) · De-Esser · Breath – jeweils Live-Anzeige + Regler
    { auto c = cardDyn.reduced (12, 0); int y = cardDyn.getY() + 44;
      const int kh = 104, half = c.getWidth() / 2;
      riderScreen.setBounds (c.getX(), y, c.getWidth(), 84); y += 88;
      lift.setBounds (c.getX(), y, half, kh); tame.setBounds (c.getX() + half, y, half, kh); y += kh + 10;
      // freien Platz unten auf die beiden Anzeigen (De-Esser, Breath) verteilen
      const int spare = jmax (0, cardDyn.getBottom() - 8 - (y + 44 + kh + 10 + 44 + kh));
      const int sh = 40 + jmin (40, spare / 2);
      deessScreen.setBounds (c.getX(), y, c.getWidth(), sh); y += sh + 4;
      deess.setBounds (c.getX() + (c.getWidth() - 110) / 2, y, 110, kh); y += kh + 10;
      breathScreen.setBounds (c.getX(), y, c.getWidth(), sh); y += sh + 4;
      breath.setBounds (c.getX() + (c.getWidth() - 110) / 2, y, 110, jmin (kh, cardDyn.getBottom() - y - 8));
      deltaBtn[0].setBounds (deess.getRight() + 2, deess.getY() + 2, 22, 20);
      deltaBtn[1].setBounds (breath.getRight() + 2, breath.getY() + 2, 22, 20); }
    // REPAIR: De-Harsh · De-Reverb · De-Pop
    { auto c = cardRes.reduced (12, 0); int y = cardRes.getY() + 44;
      const int kh = 104;
      harshScreen.setBounds (c.getX(), y, c.getWidth(), 116); harshRange.setBounds (harshScreen.getBounds()); y += 120;
      deharsh.setBounds (c.getX() + (c.getWidth() - 110) / 2, y, 110, kh); y += kh + 8;
      dereverbScreen.setBounds (c.getX(), y, c.getWidth(), 56); y += 60;
      dereverb.setBounds (c.getX() + (c.getWidth() - 110) / 2, y, 110, kh); y += kh + 8;
      depopScreen.setBounds (c.getX(), y, c.getWidth(), 40); y += 44;
      { const int half = c.getWidth() / 2, hh = jmin (kh, cardRes.getBottom() - y - 8);
        depop.setBounds (c.getX(), y, half, hh); denoise.setBounds (c.getX() + half, y, c.getWidth() - half, hh);
        deltaBtn[3].setBounds (depop.getRight() - 22, y, 22, 20); deltaBtn[4].setBounds (denoise.getRight() - 22, y, 22, 20); }
      deltaBtn[2].setBounds (dereverb.getRight() + 2, dereverb.getY() + 2, 22, 20); }
    // COLOR: drei eigene Kästchen mit An/Aus
    { const int x = cardColor.getX() + 10, w = cardColor.getWidth() - 20;
      boxSat  = { x, cardColor.getY() + 12, w, 222 };
      boxLofi = { x, boxSat.getBottom() + 8, w, 196 };
      boxDbl  = { x, boxLofi.getBottom() + 8, w, cardColor.getBottom() - boxLofi.getBottom() - 20 };
      auto place = [] (Rectangle<int> b, Component& power, Component* tiles, Component* screen, Component& knob)
      {
          power.setBounds (b.getX() + 8, b.getY() + 6, 24, 24);
          if (tiles != nullptr)
          {
              auto inner = b.withTrimmedTop (34).reduced (6, 6);
              tiles->setBounds (inner.removeFromLeft (inner.getWidth() * 46 / 100));
              inner.removeFromLeft (4);
              screen->setBounds (inner.removeFromTop (54));
              knob.setBounds (inner.withTrimmedTop (2));
          }
          else knob.setBounds (b.getX() + (b.getWidth() - 100) / 2, b.getY() + 30, 100, b.getHeight() - 34);
      };
      place (boxSat, satPower, &satTypes, &satScreen, satAmt);
      place (boxLofi, lofiPower, &lofiTypes, &lofiScreen, lofiAmt);
      place (boxDbl, dblPower, nullptr, nullptr, width); }
    // DELAY
    { auto c = cardDly.reduced (12, 0); int y = cardDly.getY() + 42;
      dlyOn.setBounds (cardDly.getRight() - 58, cardDly.getY() + 12, 46, 22);
      dlyExt.setBounds (c.getX(), y, c.getWidth(), 22); dlyHfxNote.setBounds (dlyExt.getBounds()); y += 28;
      dlyScreen.setBounds (c.getX(), y, c.getWidth(), 64); y += 70;
      dlyTypes.setBounds (c.getX() - 2, y, c.getWidth() + 4, 60); y += 66;
      dlyDiv.setBounds (c.getX() + 24, y, c.getWidth() - 48, 24); y += 32;
      const int kw = c.getWidth() / 2, kh = (cardDly.getBottom() - y - 12) / 2;
      dlyFb.setBounds (c.getX(), y, kw, kh); dlyMix.setBounds (c.getX() + kw, y, kw, kh);
      dlyDuck.setBounds (c.getX(), y + kh, kw, kh); dlyWidth.setBounds (c.getX() + kw, y + kh, kw, kh); }
    // REVERB
    { auto c = cardRev.reduced (12, 0); int y = cardRev.getY() + 42;
      revOn.setBounds (cardRev.getRight() - 58, cardRev.getY() + 12, 46, 22);
      revExt.setBounds (c.getX(), y, c.getWidth(), 22); revHfxNote.setBounds (revExt.getBounds()); y += 28;
      revScreen.setBounds (c.getX(), y, c.getWidth(), 64); y += 70;
      revTypes.setBounds (c.getX() - 2, y, c.getWidth() + 4, 60); y += 72;
      const int big = (cardRev.getBottom() - y - 12) * 55 / 100;
      revSize.setBounds (c.getX() + (c.getWidth() - 140) / 2, y, 140, big); y += big;
      const int kw = c.getWidth() / 2;
      revMix.setBounds (c.getX(), y, kw, cardRev.getBottom() - y - 12); revDuck.setBounds (c.getX() + kw, y, kw, cardRev.getBottom() - y - 12); }
}

// Schriftgröße geändert: fest gesetzte Schriften nachziehen
void ChainPage::lookAndFeelChanged()
{
    for (auto* l : { &dlyHfxNote, &revHfxNote }) l->setFont (font (10.0f));
    repaint();
}

void ChainPage::openEq()
{
    auto* host = getParentComponent();               // über alle Seiten legen (inkl. Kopfzeile)
    if (host == nullptr || eqWindow != nullptr) return;
    auto w = std::make_unique<kmeq::EqWindow> (proc);
    Component::SafePointer<ChainPage> self (this);
    w->onClose = [self] { MessageManager::callAsync ([self] { if (auto* cp = self.getComponent()) cp->eqWindow.reset(); }); };
    w->setBounds (host->getLocalBounds());
    host->addAndMakeVisible (*w);
    w->grabKeyboardFocus();
    eqWindow = std::move (w);
}

void ChainPage::tick (float)
{
    if (const bool x = param (proc, pid::pushX) > 0.5f; x != pushXShown)
    {   // EXTREME: Bogen kräftiger, Anzeige 100 .. 200 %
        pushXShown = x; push.slider.getProperties().set ("extreme", x); push.slider.updateText(); push.repaint();
    }
    if (const bool ea = eqBtn.isActive && eqBtn.isActive(); ea != eqActShown) { eqActShown = ea; eqBtn.repaint(); }
    if (const bool x = param (proc, pid::bodyX) > 0.5f; x != bodyXShown)
    {   // LOW END+: Bogen rot, Anzeige bis 200 %
        bodyXShown = x; body.slider.getProperties().set ("extreme", x); body.slider.updateText(); body.repaint();
    }
    if (const int ct = (int) param (proc, pid::compType); ct != shownComp)
    {
        shownComp = ct; cache.invalidate(); repaint();
        const int et = choices::compEngine[jlimit (0, 2, ct)];
        compSel.setTooltip (et == 2 ? tr ("VELVET:  silky · present · noble", "SAMT:  seidig · präsent · edel")
                          : et == 1 ? tr ("OPTO:  soft · smooth · musical", "OPTO:  weich · glatt · musikalisch")
                                    : tr ("PUSH:  loud · dense · upfront", "DRUCK:  laut · dicht · nach vorne"));
    }
    auto& m = proc.meters;
    // feine Messverläufe holen (alle ~5 ms ein Punkt)
    const int nNew = chainH.pull (proc.chainScope()) + spaceH.pull (proc.spaceScope());
    for (size_t i = 0; i < harshL.size(); ++i) { const float v = m.harshLvl[i].load(); harshL[i] = (harshL[i] < -99.0f || harshL[i] == 0.0f) ? v : harshL[i] * 0.6f + v * 0.4f; }
    { float pk = 0.0f; for (int k = 0; k < 8; ++k) pk = jmax (pk, chainH.ago (k).satIn); satPk = jmax (pk, satPk * 0.86f); }
    const float rv = m.rider.load();
    riderHist[(size_t) riderPos] = rv; riderPos = (riderPos + 1) % (int) riderHist.size();
    float hs = 0;
    for (size_t i = 0; i < harsh.size(); ++i) { harsh[i] = harsh[i] * 0.5f + m.harsh[i].load() * 0.5f; hs += harsh[i]; }
    deessV = deessV * 0.6f + m.deess.load() * 0.4f;
    breathLvl[(size_t) breathPos] = Decibels::gainToDecibels (m.inPeak.load() + 1e-6f, -100.0f);
    breathFlag[(size_t) breathPos] = m.breathK.load(); breathPos = (breathPos + 1) % (int) breathLvl.size();
    breathV = m.breathDb.load();
    popV = popV * 0.5f + (-m.popDb.load()) * 0.5f; clickV = jmax (clickV * 0.8f, m.clickAct.load());
    dereverbV = dereverbV * 0.7f + m.dereverb.load() * 0.3f;
    satV = m.sat.load(); lofiV = m.lofi.load();
    dlyV = m.dly.load(); dlyDuckV = dlyDuckV * 0.7f + m.dlyDuck.load() * 0.3f;
    revV = m.rev.load(); revDuckV = revDuckV * 0.7f + m.revDuck.load() * 0.3f;

    // nur neu zeichnen, was sich wirklich geändert hat
    if (meters.setValues (m.grDown.load(), m.up.load(), m.net.load(), m.limit.load(), m.inPeak.load(), m.outPeak.load())) meters.repaint();
    // Verläufe laufen weiter, solange Audio kommt; sonst nur bei Änderungen neu zeichnen
    // laufende Verläufe mit 20 Bildern pro Sekunde (2 von 3 Takten) – sieht flüssig aus und spart ein Drittel Rechenzeit
    const bool flowing = nNew > 0 && (++scrollTick % 3) != 0;
    if (flowing || changed (pRider, rv, 0.02f)) riderScreen.repaint();
    if (flowing || changed (pHarsh, hs, 0.05f)) harshScreen.repaint();
    if (flowing || changed (pDeess, deessV + param (proc, pid::deess), 0.05f)) deessScreen.repaint();
    if (flowing || changed (pBreath, param (proc, pid::breath), 0.05f)) breathScreen.repaint();
    if (flowing || changed (pPop, popV + clickV * 10.0f, 0.05f)) depopScreen.repaint();
    if (flowing || changed (pDerev, dereverbV + param (proc, pid::dereverb), 0.05f)) dereverbScreen.repaint();
    if (changed (pSat, satPk * 1000 + param (proc, pid::satAmt) + param (proc, pid::satType) * 1000, 0.05f)) satScreen.repaint();
    if (changed (pLofi, lofiV * 100 + param (proc, pid::lofiType) * 1000 + param (proc, pid::lofiAmt) * 7, 0.05f)) lofiScreen.repaint();
    if (changed (pDly, spaceH.ago (0).dlyWet + spaceH.ago (0).dlyDuck * 100 + param (proc, pid::dlyFb) + param (proc, pid::dlyType) * 1000 + param (proc, pid::dlyDiv) * 77 + m.bpm.load() * 3, 0.1f)) dlyScreen.repaint();
    if (changed (pRev, spaceH.ago (0).revWet + spaceH.ago (0).revDuck * 100 + param (proc, pid::revSize) + param (proc, pid::revType) * 1000, 0.1f)) revScreen.repaint();

    const bool cOn = param (proc, pid::cleanOn) > 0.5f, sOn = param (proc, pid::spaceOn) > 0.5f;
    dim ({ &riderScreen, &deessScreen, &breathScreen, &harshScreen, &harshRange, &dereverbScreen, &depopScreen, &lift, &tame, &deess, &breath, &deharsh, &dereverb, &depop, &denoise,
           &deltaBtn[0], &deltaBtn[1], &deltaBtn[2], &deltaBtn[3], &deltaBtn[4] }, cOn);
    dim ({ &push, &compSel }, param (proc, pid::mainOn) > 0.5f);
    dim ({ &satScreen, &satTypes, &satAmt }, param (proc, pid::satOn) > 0.5f);
    dim ({ &lofiScreen, &lofiTypes, &lofiAmt }, param (proc, pid::lofiOn) > 0.5f);
    dim ({ &width }, param (proc, pid::dblOn) > 0.5f);
    // HARMONIC FX (Delay bzw. Hall dort an) ersetzt das jeweilige Modul hier -> deaktiviert
    const bool hfx = param (proc, pid::hfxOn) > 0.5f;
    const bool dX = hfx && param (proc, pid::hxDlyExt) > 0.5f, rX = hfx && param (proc, pid::hxRevExt) > 0.5f;
    dim ({ &dlyScreen, &dlyTypes, &dlyDiv, &dlyFb, &dlyMix, &dlyDuck, &dlyWidth, &dlyOn }, sOn && param (proc, pid::dlyOn) > 0.5f && ! dX);
    dim ({ &revScreen, &revTypes, &revSize, &revMix, &revDuck, &revOn }, sOn && param (proc, pid::revOn) > 0.5f && ! rX);
    for (auto* c : std::initializer_list<Component*> { &dlyScreen, &dlyTypes, &dlyFb, &dlyMix, &dlyDuck, &dlyWidth, &dlyOn }) if (c->isEnabled() == dX) c->setEnabled (! dX);
    for (auto* c : std::initializer_list<Component*> { &revScreen, &revTypes, &revSize, &revMix, &revDuck, &revOn }) if (c->isEnabled() == rX) c->setEnabled (! rX);
    if (dlyHfxNote.isVisible() != dX) dlyHfxNote.setVisible (dX);
    if (revHfxNote.isVisible() != rX) revHfxNote.setVisible (rX);
    const bool divEnabled = ! dX && (int) param (proc, pid::dlyType) != km::TempoDelay::Slapback;
    if (dlyDiv.isEnabled() != divEnabled) dlyDiv.setEnabled (divEnabled);
}

//==============================================================================
CreativePage::CreativePage (KMVocalPushProcessor& p)
    : proc (p), revDiv (p.apvts, pid::cRevDiv, kmlang::items (choices::revDiv)), gateDiv (p.apvts, pid::cGateDiv, choices::gateDiv),
      octMode (p.apvts, pid::cOctMode, kmlang::items (choices::octMode)),
      monsterL (p.apvts, pid::cMonsterL, tr ("LEFT", "LINKS")), monsterR (p.apvts, pid::cMonsterR, tr ("RIGHT", "RECHTS")),
      glideLen (p.apvts, pid::cGlideLen, tr ("REVERB LENGTH", "HALL-LÄNGE")), glideDepth (p.apvts, pid::cGlideDepth, tr ("GLIDE DEPTH", "GLEIT-TIEFE")),
      glideStart (p.apvts, pid::cGlideStart, tr ("GLIDE-START", "GLEIT-START")), glideTempo (p.apvts, pid::cGlideTempo, tr ("GLIDE TIME", "GLEIT-DAUER")),
      glideCut (p.apvts, pid::cGlideLC, pid::cGlideHC), octCut (p.apvts, pid::cOctLC, pid::cOctHC),
      choirRoll (p.apvts),
      pitchOn (p.apvts, pid::cPitchOn, tr ("GO", "LOS")), pitchMode (p.apvts, pid::cPitchMode, kmlang::items (choices::pitchMode)),
      pitchTime (p.apvts, pid::cPitchTime, kmlang::items (choices::pitchTime)), pitchDepth (p.apvts, pid::cPitchDepth, tr ("DEPTH", "TIEFE")),
      pitchLevel (p.apvts, pid::cPitchLevel, tr ("DUB LVL", "DUB-PEGEL"))
{
    const String titles[km::cfCount] = { "WARM OCTAVE", tr ("DOUBLE TRACKS", "DOPPELSPUREN"), tr ("KIDS CHOIR", "KINDERCHOR"), "STADIUM CHANT", tr ("MONSTER GANG", "MONSTER-BANDE"),
                                         "VINYL GHOST", "RHYTHMIC GATE", "GLIDE REVERB", tr ("REVERSE HALL", "RÜCKWÄRTS-HALL") };
    const String texts[km::cfCount] = {
        tr ("Warm, slightly rough lower octave. MONO = centered, WIDE = very wide.", "Warme, leicht angeraute Unteroktave. MONO = mittig, BREIT = sehr breit."),
        tr ("Like real second takes – dense, wide, alive.", "Wie echte zweite Takes – dicht, breit, lebendig."),
        tr ("A bright kids choir sings along. Above the limit line it sings unison.", "Ein heller Kinderchor singt mit. Ab der Grenzlinie singt er unisono."),
        tr ("A whole stadium sings along.", "Ein ganzes Stadion singt mit."),
        tr ("Menacing gang – depth adjustable left and right.", "Bedrohliche Gang – Tiefe links und rechts einstellbar."),
        tr ("Old vinyl copy, wide and dusty.", "Alte Schallplatten-Kopie, breit und staubig."),
        tr ("Rhythmic gate. At 100 % only the gated voice remains.", "Rhythmisches Gate. Bei 100 % nur noch gegatete Stimme."),
        String(),
        tr ("Reverse reverb before every syllable (latency).", "Rückwärts-Hall vor jeder Silbe (Latenz).") };

    for (int i = 0; i < km::cfCount; ++i)
    {
        auto& c = cards[(size_t) i];
        c.title = titles[i]; c.text = texts[i];
        c.screen = std::make_unique<VisualScreen> ("");
        c.fader = std::make_unique<Fader> (p.apvts, pid::creative[i], tr ("LEVEL", "PEGEL"));
        c.solo = std::make_unique<Toggle> (p.apvts, pid::creative[i] + "Solo", "S");
        c.solo->setTooltip (tr ("Solo: original vocal muted, only this effect", "Solo: Originalstimme stumm, nur dieser Effekt"));
        c.power = std::make_unique<PowerButton> (p.apvts, pid::creative[i] + "On");
        c.power->setTooltip (tr ("Effect on/off (great for automation in your DAW)", "Effekt ein/aus (gut zum Automatisieren in der DAW)"));
        addAndMakeVisible (*c.screen); addAndMakeVisible (*c.fader); addAndMakeVisible (*c.solo); addAndMakeVisible (*c.power);
    }
    for (auto* c : std::initializer_list<Component*> { &revDiv, &gateDiv, &monsterL, &monsterR, &glideLen, &glideDepth, &glideStart, &glideTempo, &glideCut, &octCut, &octMode, &choirOpen, &pitchScreen, &pitchOn, &pitchMode, &pitchTime, &pitchDepth, &pitchLevel })
        addAndMakeVisible (c);
    // Start und Dauer hängen von der Länge ab -> Anzeige in Sekunden, die sich mitbewegt
    auto glideShape = [this] { return km::GlideVerb::shapeFrom (param (proc, pid::cGlideLen), param (proc, pid::cGlideDepth),
                                                                 param (proc, pid::cGlideStart) / 100.0f, param (proc, pid::cGlideTempo) / 100.0f); };
    glideStart.valueText = [glideShape] (double) { return String (glideShape().start, 1) + " s"; };
    glideTempo.valueText = [glideShape] (double) { return String (glideShape().tempo, 1) + " s"; };
    for (auto* m : { &glideLen, &glideDepth, &glideStart, &glideTempo })
        m->onChange = [this] { glideStart.repaint(); glideTempo.repaint(); cards[km::cfGlide].screen->repaint(); };
    monsterL.setTooltip (tr ("How low the left voice sounds (-1 to -12 semitones)", "Wie tief die linke Stimme klingt (-1 bis -12 Halbtöne)"));
    monsterR.setTooltip (tr ("How low the right voice sounds (-1 to -12 semitones)", "Wie tief die rechte Stimme klingt (-1 bis -12 Halbtöne)"));
    glideLen.setTooltip (tr ("How long the reverb rings", "Wie lange der Hall klingt"));
    glideDepth.setTooltip (tr ("How far the reverb glides down (0 to 12 semitones)", "Wie tief der Hall nach unten gleitet (0 bis 12 Halbtöne)"));
    glideStart.setTooltip (tr ("How long the reverb stays at the original pitch (share of the reverb length)", "Wie lange der Hall noch in Originaltonhöhe bleibt (Anteil der Hall-Länge)"));
    glideTempo.setTooltip (tr ("How long the glide takes to reach the depth (share of the remaining time)", "Wie lange der Glide bis zur Tiefe braucht (Anteil der restlichen Zeit)"));
    choirOpen.setTooltip (tr ("Open the note view and set the octave limit", "Notenansicht öffnen und die Oktavgrenze einstellen"));
    choirOpen.onClick = [this]
    {
        if (rollBox != nullptr) { rollBox->dismiss(); return; }
        auto* top = getTopLevelComponent();
        choirRoll.setSize (480, 240);
        auto* box = new CallOutBox (choirRoll, top->getLocalArea (&choirOpen, choirOpen.getLocalBounds()), top);
        rollBox = box;
        box->enterModalState (true, nullptr, true);
    };
    pitchOn.setTooltip (tr ("GO: the drift starts – when the time is up, the voice returns to normal automatically", "LOS: Drift startet, nach Ablauf der Zeit wird die Stimme automatisch wieder normal"));
    pitchMode.setTooltip (tr ("MAIN: the lead vocal gets pitched  ·  DUB: the lead stays, a drifting copy with echo is added", "HAUPT: Hauptstimme wird gepitcht  ·  DUB: Hauptstimme bleibt, driftende Kopie mit Echo kommt dazu"));
    octMode.setTooltip (tr ("MONO = centered, WIDE = very wide", "MONO = mittig, BREIT = sehr breit"));

    auto act = [this] (int i, float k) { return 0.25f + 0.75f * jlimit (0.0f, 1.0f, lv[(size_t) i] * k); };
    auto wave = [] (Graphics& g, Rectangle<float> r, float yOff, float amp, float freq, float phase, Colour c, float th, float xFrom = 0.0f, float xTo = 1.0f)
    {
        Path p;
        for (int i = 0; i <= 60; ++i)
        {
            const float x = xFrom + (xTo - xFrom) * i / 60.0f;
            const Point<float> pt (r.getX() + x * r.getWidth(), r.getCentreY() + yOff + std::sin (x * freq + phase) * amp);
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (c); g.strokePath (p, PathStrokeType (th));
    };
    // Echter Pegelverlauf einer Ebene (letzte 4 s, alle ~5 ms ein Punkt): gespiegelt wie eine Wellenform oder von unten
    auto envelope = [this] (Graphics& g, Rectangle<float> r, int idx, Colour c1, Colour c2, bool mirror, float step = 1.0f)
    {
        const float lo = -54.0f, hi = -6.0f;
        RectangleList<float> bars;
        kmscope::columns (r, 4.0, step, [&] (float x, int k0, int k1)
        {
            float v = -100.0f; for (int k = k0; k < k1; ++k) v = jmax (v, creH.ago (k).cre[(size_t) idx]);
            const float h = jlimit (0.0f, 1.0f, (v - lo) / (hi - lo));
            if (h <= 0.005f) return;
            if (mirror) bars.addWithoutMerging ({ x - step * 0.4f, r.getCentreY() - h * r.getHeight() * 0.5f, jmax (0.8f, step * 0.8f), jmax (1.0f, h * r.getHeight()) });
            else bars.addWithoutMerging ({ x - step * 0.4f, r.getBottom() - h * r.getHeight(), jmax (0.8f, step * 0.8f), h * r.getHeight() });
        });
        g.setGradientFill (ColourGradient (c1.withAlpha (0.85f), r.getX(), 0, c2.withAlpha (0.85f), r.getRight(), 0, false));
        g.fillRectList (bars);
    };
    auto dbTag = [this] (Graphics& g, Rectangle<float> r, int idx, Justification j = Justification::bottomLeft)
    {
        float v = -100.0f; for (int k = 0; k < 40; ++k) v = jmax (v, creH.ago (k).cre[(size_t) idx]);
        kmscope::tag (g, r, v > -59.0f ? String (roundToInt (v)) + " dB" : String ("-"), j, v > -59.0f ? col::sText : col::sDim, 7.5f, v > -59.0f);
    };
    cards[km::cfOctave].screen->drawVisual = [this, envelope, dbTag] (Graphics& g, Rectangle<float> r)
    {
        g.setColour (Colours::white.withAlpha (0.08f)); g.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
        envelope (g, r.reduced (0, 10), km::cfOctave, col::gold, col::orange, true);
        dbTag (g, r, km::cfOctave);
        const bool wide = (int) param (proc, pid::cOctMode) == 1;
        screenText (g, r, wide ? "L  -12" : "-12", Justification::topLeft, 9.0f, col::sText); if (wide) screenText (g, r, "-12  R", Justification::topRight, 9.0f, col::sText);
        screenText (g, r, wide ? tr ("WIDE", "BREIT") : tr ("MONO", "MONO"), Justification::bottomRight, 8.5f, col::sDim);
    };
    cards[km::cfDouble].screen->drawVisual = [this, envelope, dbTag] (Graphics& g, Rectangle<float> r)
    {
        // drei Takes übereinander (je ein Drittel), alle mit dem echten Pegel der Ebene
        auto body = r.reduced (0, 4).withTrimmedBottom (8);
        for (int k = 0; k < 3; ++k)
            envelope (g, body.withHeight (body.getHeight() / 3.0f).translated (0, k * body.getHeight() / 3.0f).reduced (0, 1), km::cfDouble, brand (k / 3.0f), brand (k / 3.0f + 0.3f), true, 2.0f);
        dbTag (g, r, km::cfDouble);
    };
    cards[km::cfChoir].screen->drawVisual = [this, act, envelope] (Graphics& g, Rectangle<float> r)
    {
        // Animation der Kinderstimmen (wie vorher) + dezent: aktueller Ton und Modus
        const float a = act (km::cfChoir, 6.0f);
        for (int i = 0; i < 8; ++i)
        {
            const float x = r.getX() + r.getWidth() * (0.07f + 0.124f * i);
            const float y = r.getCentreY() + 4.0f + (i % 2 ? 7.0f : -5.0f) + std::sin (ph * 0.2f + i * 1.3f) * 3.0f * a;
            const float sz = 8.0f + 2.0f * a;
            g.setColour (brand (i / 8.0f).withAlpha (0.3f + 0.7f * a)); g.fillEllipse (x - sz * 0.5f, y - sz, sz, sz);
            g.fillRoundedRectangle (x - sz * 0.6f, y + 1, sz * 1.2f, sz * 1.1f, 4.0f);
        }
        envelope (g, r.withTrimmedTop (r.getHeight() - 10), km::cfChoir, col::gold, col::orange, false);
        screenText (g, r, choirLowNow ? tr ("UNISON", "UNISONO") : "+12", Justification::topLeft, 9.5f, choirLowNow ? col::orange : col::sText);
        if (pitchHz > 0) screenText (g, r, choices::noteName (roundToInt (69.0 + 12.0 * std::log2 (pitchHz / 440.0))), Justification::topRight, 9.5f, col::sText);
    };
    cards[km::cfStadium].screen->drawVisual = [this, dbTag] (Graphics& g, Rectangle<float> r)
    {
        // Publikum als Punkt-Matrix: Spalte = Zeit (letzte 4 s), Reihe = Pegel – je lauter, desto mehr Reihen „stehen auf“
        const int cols = 24, rows = 6;
        auto area = r.withTrimmedBottom (10);
        for (int c = 0; c < cols; ++c)
        {
            const int k0 = (cols - 1 - c) * 800 / cols, k1 = (cols - c) * 800 / cols;
            float v = -100.0f; for (int k = k0; k < k1; ++k) v = jmax (v, creH.ago (k).cre[km::cfStadium]);
            const int lit = jlimit (0, rows, (int) std::round ((v + 54.0f) / 48.0f * rows));
            for (int row = 0; row < rows; ++row)
            {
                const float x = area.getX() + area.getWidth() * (c + 0.5f + (row % 2) * 0.25f) / (cols + 0.25f);
                const float y = area.getBottom() - area.getHeight() * (row + 0.5f) / rows;
                g.setColour (row < lit ? brand ((float) row / rows) : Colours::white.withAlpha (0.07f));
                g.fillEllipse (x - 2.2f, y - 2.2f, 4.4f, 4.4f);
            }
        }
        dbTag (g, r, km::cfStadium);
    };
    cards[km::cfMonster].screen->drawVisual = [this, envelope, dbTag] (Graphics& g, Rectangle<float> r)
    {
        g.setColour (Colours::white.withAlpha (0.08f)); g.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
        envelope (g, r.reduced (0, 10), km::cfMonster, col::orange, col::red, true);
        dbTag (g, r, km::cfMonster);
        screenText (g, r, "L  -3", Justification::topLeft, 9.0f, col::sText); screenText (g, r, "-6  R", Justification::topRight, 9.0f, col::sText);
    };
    cards[km::cfVinyl].screen->drawVisual = [this, act, envelope, dbTag] (Graphics& g, Rectangle<float> r)
    {
        const float a = act (km::cfVinyl, 10.0f);
        const auto c = r.getCentre(); const float R = r.getHeight() * 0.45f;
        g.setColour (Colours::white.withAlpha (0.08f + 0.1f * a)); g.fillEllipse (c.x - R, c.y - R, R * 2, R * 2);
        for (int i = 1; i < 6; ++i) { const float rr = R * i / 6.0f; g.setColour (Colours::black.withAlpha (0.35f)); g.drawEllipse (c.x - rr, c.y - rr, rr * 2, rr * 2, 1.0f); }
        g.setColour (brand (0.3f).withAlpha (0.5f + 0.5f * a)); g.fillEllipse (c.x - R * 0.25f, c.y - R * 0.25f, R * 0.5f, R * 0.5f);
        const float ang = ph * 0.12f;
        g.setColour (Colours::white.withAlpha (0.6f)); g.drawLine (c.x, c.y, c.x + std::cos (ang) * R * 0.9f, c.y + std::sin (ang) * R * 0.9f, 1.0f);
        envelope (g, r.withTrimmedTop (r.getHeight() - 10).withTrimmedLeft (r.getWidth() * 0.62f), km::cfVinyl, col::gold, col::orange, false);
        dbTag (g, r, km::cfVinyl);
    };
    cards[km::cfGate].screen->drawVisual = [this, envelope, dbTag] (Graphics& g, Rectangle<float> r)
    {
        // echter Pegel des Gates: jede Öffnung des Rhythmus ist als eigener Balken zu sehen
        g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (r.withTrimmedTop (4).withTrimmedBottom (10));
        envelope (g, r.withTrimmedTop (4).withTrimmedBottom (10), km::cfGate, col::gold, col::red, false, 1.0f);
        dbTag (g, r, km::cfGate);
    };
    cards[km::cfGlide].screen->drawVisual = [this, act, glideShape, envelope] (Graphics& g, Rectangle<float> r)
    {
        // Tonhöhenkurve des Halls über die Zeit + Lautstärke-Ausklang; fallende Sterne, solange der Effekt klingt
        const auto sh = glideShape();
        const float a = act (km::cfGlide, 10.0f);
        auto plot = r.withTrimmedTop (12).withTrimmedBottom (2);
        Path env; env.startNewSubPath (plot.getX(), plot.getBottom());
        for (int i = 0; i <= 60; ++i) { const float tt = i / 60.0f; env.lineTo (plot.getX() + tt * plot.getWidth(), plot.getBottom() - std::exp (-4.0f * tt) * plot.getHeight()); }
        env.lineTo (plot.getRight(), plot.getBottom()); env.closeSubPath();
        g.setColour (Colours::white.withAlpha (0.07f)); g.fillPath (env);
        auto yFor = [&] (double st) { return (float) (plot.getY() + plot.getHeight() * (-st / 12.0) * 0.92); };
        g.setColour (Colours::white.withAlpha (0.12f));
        for (int st = 0; st <= 12; st += 6) g.fillRect (plot.getX(), yFor (-st), plot.getWidth(), 1.0f);
        Path curve;
        for (int i = 0; i <= 80; ++i)
        {
            const double age = sh.len * i / 80.0;
            const Point<float> pt (plot.getX() + plot.getWidth() * i / 80.0f, yFor (km::GlideVerb::semisAt (sh, age)));
            if (i == 0) curve.startNewSubPath (pt); else curve.lineTo (pt);
        }
        g.setGradientFill (ColourGradient (col::gold, plot.getX(), 0, col::red, plot.getRight(), 0, false));
        g.strokePath (curve, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        // Startpunkt markieren
        const float xs = plot.getX() + plot.getWidth() * (float) (sh.start / sh.len);
        g.setColour (col::sText.withAlpha (0.5f)); g.fillRect (xs - 0.5f, plot.getY(), 1.0f, plot.getHeight());
        // fallende Sterne entlang der Kurve
        if (a > 0.3f)
            for (int k = 0; k < 5; ++k)
            {
                const float tt = std::fmod (ph * 0.06f + k * 0.2f, 1.0f);
                const float x = plot.getX() + plot.getWidth() * tt, y = yFor (km::GlideVerb::semisAt (sh, sh.len * tt));
                g.setColour (Colours::white.withAlpha ((1.0f - tt) * (a - 0.25f)));
                g.fillEllipse (x - 2.5f, y - 2.5f, 5.0f, 5.0f);
            }
        envelope (g, plot.withTrimmedTop (plot.getHeight() * 0.6f), km::cfGlide, Colours::white.withAlpha (0.5f), Colours::white.withAlpha (0.5f), false);
        screenText (g, r, String (sh.len, 1) + " s", Justification::topLeft, 9.0f, col::sText);
        screenText (g, r, sh.depth < 0.5 ? String ("0 ST") : "-" + String (roundToInt (sh.depth)) + " ST", Justification::topRight, 9.0f, col::sText);
    };
    cards[km::cfReverse].screen->drawVisual = [this, act, envelope] (Graphics& g, Rectangle<float> r)
    {
        const float a = act (km::cfReverse, 10.0f);
        const bool pre = true;
        Path p; p.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i <= 60; ++i) { const float tt = i / 60.0f; p.lineTo (r.getX() + tt * r.getWidth() * 0.78f, r.getBottom() - std::pow (tt, 2.5f) * r.getHeight() * 0.85f); }
        p.lineTo (r.getX() + r.getWidth() * 0.78f, r.getBottom()); p.closeSubPath();
        g.setGradientFill (ColourGradient (Colour (0xffb8c4ff).withAlpha (0.1f), r.getX(), r.getBottom(), Colour (0xffb8c4ff).withAlpha (0.3f + 0.6f * a), r.getX() + r.getWidth() * 0.78f, r.getY(), false));
        g.fillPath (p);
        g.setColour (col::sText); g.fillRect (r.getX() + r.getWidth() * 0.78f, r.getY(), 2.0f, r.getHeight());
        screenText (g, r.withLeft (r.getX() + r.getWidth() * 0.8f), pre ? tr ("WORD", "WORT") : "", Justification::centredLeft, 9.0f, col::sText);
        envelope (g, r.withTrimmedTop (r.getHeight() - 12).withRight (r.getX() + r.getWidth() * 0.76f), km::cfReverse, Colour (0xffb8c4ff), col::sText, false);
        screenText (g, r, tr ("LATENCY ", "LATENZ ") + String (latMs) + " ms", Justification::topLeft, 9.0f, col::sText); ignoreUnused (pre);
    };
    pitchScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const bool on = param (proc, pid::cPitchOn) > 0.5f, dub = (int) param (proc, pid::cPitchMode) == 1;
        const float depth = param (proc, pid::cPitchDepth);
        const float y0 = r.getY() + r.getHeight() * 0.18f, y1 = y0 + r.getHeight() * 0.7f * depth / 12.0f;
        if (dub) { g.setColour (Colours::white.withAlpha (0.35f)); g.fillRect (r.getX(), y0 - 1, r.getWidth(), 2.0f); }
        Path p; p.startNewSubPath (r.getX(), y0); p.lineTo (r.getX() + r.getWidth() * 0.72f, y1); p.lineTo (r.getRight(), y1);
        g.setColour (on ? col::orange : col::sDim); g.strokePath (p, PathStrokeType (on ? 3.0f : 2.0f));
        screenText (g, r, "-" + String (roundToInt (depth)) + " ST", Justification::bottomLeft, 9.5f, col::sText);
        screenText (g, r, choices::pitchTime[jlimit (0, 5, (int) param (proc, pid::cPitchTime))], Justification::bottomRight, 9.5f, col::sText);
        const float prog = proc.meters.pitchProgress.load();
        if (on && prog > 0.0f)
        {
            const float px = r.getX() + r.getWidth() * 0.72f * prog, py = y0 + (y1 - y0) * prog;
            g.setColour (Colours::white); g.fillEllipse (px - 4, py - 4, 8, 8);
        }
        screenText (g, r, on ? (dub ? "DUB GO" : "MAIN GO") : (dub ? "DUB" : tr ("MAIN", "HAUPT")), Justification::topRight, 9.5f, on ? col::orange : col::sDim);
    };
}

void CreativePage::renderStatic (Graphics& g)
{
    const auto& t = th();
    drawBackground (g, getLocalBounds().toFloat());
    drawHeader (g, kmLogo(), getWidth(), getHeight());
    drawSectionLabel (g, Rectangle<float> (0, 70, (float) getWidth(), 16), tr ("CREATIVE LAYERS", "KREATIV-EBENEN"));
    for (int i = 0; i < km::cfCount; ++i)
    {
        auto& c = cards[(size_t) i];
        drawGlassCard (g, c.bounds.toFloat(), String (i + 1).paddedLeft ('0', 2), "", 18.0f);
        g.setColour (t.text); g.setFont (font (11.0f));
        g.drawFittedText (c.title, Rectangle<int> (c.bounds.getX() + 44, c.bounds.getY() + 12, c.bounds.getWidth() - 84, 18), Justification::centredLeft, 1, 0.7f);
        g.setColour (t.dim); g.setFont (font (9.5f, false));
        const int ty = i == km::cfChoir ? c.screen->getBottom() - c.bounds.getY() + 8 : 124;
        g.drawFittedText (c.text, Rectangle<int> (c.bounds.getX() + 98, c.bounds.getY() + ty, c.bounds.getWidth() - 108, 64), Justification::topLeft, 5, 0.9f);
    }
    auto& rv = cards[km::cfReverse].bounds;
    g.setColour (t.dim); g.setFont (font (9.0f));
    g.drawText (tr ("LENGTH", "LÄNGE"), rv.getX() + 98, rv.getBottom() - 60, rv.getWidth() - 108, 12, Justification::centredLeft);
    auto& gt = cards[km::cfGate].bounds;
    g.drawText (tr ("RATE", "TEMPO"), gt.getX() + 98, gt.getBottom() - 60, gt.getWidth() - 108, 12, Justification::centredLeft);
    auto& chb = cards[km::cfChoir].bounds;
    g.drawText (tr ("OCTAVE LIMIT", "OKTAVGRENZE"), chb.getX() + 98, chb.getBottom() - 60, chb.getWidth() - 108, 12, Justification::centredLeft);
    auto& oc = cards[km::cfOctave].bounds;
    g.drawText ("STEREO", oc.getX() + 98, oc.getBottom() - 60, oc.getWidth() - 108, 12, Justification::centredLeft);

    // PITCHDOWN-Karte
    drawGlassCard (g, pitchCard.toFloat(), "10", "", 18.0f);
    g.setColour (t.text); g.setFont (font (11.0f));
    g.drawText (tr ("PITCHDOWN", "ABWÄRTS-PITCH"), pitchCard.getX() + 44, pitchCard.getY() + 12, pitchCard.getWidth() - 84, 18, Justification::centredLeft);
}

void CreativePage::paint (Graphics& g) { cache.draw (g, *this, [this] (Graphics& ig) { renderStatic (ig); }); }

void CreativePage::resized()
{
    cache.invalidate();
    const int top = 96, gap = 10, cols = 5;
    const int w = (getWidth() - 32 - (cols - 1) * gap) / cols;
    const int h = (getHeight() - top - 30 - gap) / 2;
    auto cell = [&] (int i) { return Rectangle<int> (16 + (i % cols) * (w + gap), top + (i / cols) * (h + gap), w, h); };
    for (int i = 0; i < km::cfCount; ++i)
    {
        const auto b = cell (i);
        auto& c = cards[(size_t) i];
        c.bounds = b;
        c.screen->setBounds (b.getX() + 10, b.getY() + 36, w - 20, 80);
        c.fader->setBounds (b.getX() + 8, b.getY() + 122, 84, h - 128);
        c.solo->setBounds (b.getRight() - 36, b.getY() + 10, 26, 20);
        c.power->setBounds (b.getRight() - 64, b.getY() + 8, 24, 24);
    }
    auto extra = [] (const Rectangle<int>& b) { return Rectangle<int> (b.getX() + 96, b.getBottom() - 46, b.getWidth() - 104, 22); };
    revDiv.setBounds (extra (cards[km::cfReverse].bounds));
    gateDiv.setBounds (extra (cards[km::cfGate].bounds));
    glideCut.setBounds (cards[km::cfGlide].screen->getBounds());
    octCut.setBounds (cards[km::cfOctave].screen->getBounds());
    {   // GLIDE REVERB: vier kompakte Regler rechts neben dem (unveränderten) LEVEL-Fader
        const auto& b = cards[km::cfGlide].bounds;
        auto col = Rectangle<int> (b.getX() + 98, b.getY() + 124, b.getWidth() - 108, b.getBottom() - b.getY() - 132);
        const int rh = jmin (40, col.getHeight() / 4);
        for (auto* m : { &glideLen, &glideDepth, &glideStart, &glideTempo }) { m->setBounds (col.removeFromTop (rh).withTrimmedBottom (6)); }
    }
    {   // MONSTER GANG: Tiefe links / rechts
        const auto& b = cards[km::cfMonster].bounds;
        auto col = Rectangle<int> (b.getX() + 98, b.getBottom() - 92, b.getWidth() - 108, 84);
        monsterL.setBounds (col.removeFromTop (42).withTrimmedBottom (6)); monsterR.setBounds (col.withTrimmedBottom (6));
    }
    octMode.setBounds (extra (cards[km::cfOctave].bounds));
    choirOpen.setBounds (extra (cards[km::cfChoir].bounds));

    pitchCard = cell (km::cfCount);
    const auto& pc = pitchCard;
    pitchScreen.setBounds (pc.getX() + 10, pc.getY() + 36, w - 20, 80);
    pitchLevel.setBounds (pc.getX() + 8, pc.getY() + 122, 84, h - 128);
    auto col = Rectangle<int> (pc.getX() + 96, pc.getY() + 124, pc.getWidth() - 104, pc.getBottom() - pc.getY() - 132);
    pitchOn.setBounds (col.removeFromTop (26)); col.removeFromTop (6);
    pitchMode.setBounds (col.removeFromTop (22)); col.removeFromTop (6);
    pitchTime.setBounds (col.removeFromTop (24)); col.removeFromTop (4);
    pitchDepth.setBounds (col.withSizeKeepingCentre (jmin (col.getWidth(), 110), col.getHeight()));
}

void CreativePage::tick (float phase)
{
    ph = phase;
    creH.pull (proc.spaceScope());                 // echte Pegelverläufe aller Ebenen
    for (int i = 0; i < km::cfCount; ++i)
    {
        lv[(size_t) i] = proc.meters.creative[(size_t) i].load();
        auto& sc = *cards[(size_t) i].screen;
        const bool cOnNow = param (proc, pid::creative[i] + "On") > 0.5f;
        const float a = cOnNow && param (proc, pid::creative[i]) > 0.5f ? 1.0f : 0.55f;
        // alle Elemente der Karte folgen dem ON/OFF-Schalter
        const float ea = cOnNow ? 1.0f : 0.55f;
        auto dimTo = [ea] (Component& c) { if (std::abs (c.getAlpha() - ea) > 0.01f) c.setAlpha (ea); };
        dimTo (*cards[(size_t) i].fader); dimTo (*cards[(size_t) i].solo);
        if (i == km::cfReverse) dimTo (revDiv);
        if (i == km::cfGate) dimTo (gateDiv);
        if (i == km::cfOctave) { dimTo (octMode); dimTo (octCut); }
        if (i == km::cfGlide) { dimTo (glideLen); dimTo (glideDepth); dimTo (glideStart); dimTo (glideTempo); dimTo (glideCut); }
        if (i == km::cfChoir) dimTo (choirOpen);
        if (i == km::cfMonster) { dimTo (monsterL); dimTo (monsterR); }
        if (std::abs (sc.getAlpha() - a) > 0.01f) sc.setAlpha (a);
        sc.repaint();
    }
    latMs = proc.meters.latencyMs.load();
    pitchHz = pitchHz > 0 && proc.meters.pitch.load() > 0 ? pitchHz * 0.6f + proc.meters.pitch.load() * 0.4f : proc.meters.pitch.load();
    choirLowNow = proc.meters.choirLow.load();
    choirRoll.push (proc.meters.pitch.load(), proc.meters.bpm.load());
    const int lim = (int) param (proc, pid::cChoirNote);
    if (lim != shownLimit) { shownLimit = lim; choirOpen.setButtonText (tr ("NOTES  ·  ", "NOTEN  ·  ") + choices::noteName (choices::choirFirstMidi + lim) + String::fromUTF8 ("  \xe2\x96\xbe")); }    const bool on = param (proc, pid::cPitchOn) > 0.5f, dub = (int) param (proc, pid::cPitchMode) == 1;
    pitchScreen.setAlpha (on ? 1.0f : 0.55f); pitchScreen.repaint();
    const float la = dub ? 1.0f : 0.35f; if (std::abs (pitchLevel.getAlpha() - la) > 0.01f) pitchLevel.setAlpha (la);
}

//==============================================================================
BigRedButton::BigRedButton (AudioProcessorValueTreeState& s) : Button ("dontpush")
{
    setClickingTogglesState (true);
    att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (s, pid::burpOn, *this);
}
void BigRedButton::paintButton (Graphics& g, bool hi, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    const float d = jmin (r.getWidth(), r.getHeight()); r = r.withSizeKeepingCentre (d, d);
    const bool on = getToggleState();
    // Gehäuse
    g.setColour (Colour (0xff1b1b1d)); g.fillEllipse (r);
    g.setColour (Colour (0xffd9a400)); g.drawEllipse (r.reduced (1.0f), 2.0f);
    // Kuppel
    auto dome = r.reduced (d * 0.12f).translated (0, down ? 2.0f : 0.0f);
    if (on) { g.setColour (Colour (0xffff2a1a).withAlpha (0.35f)); g.fillEllipse (dome.expanded (6.0f)); }
    g.setGradientFill (ColourGradient (on ? Colour (0xffff5a40) : Colour (0xffe8382a), dome.getCentreX(), dome.getY(),
                                       on ? Colour (0xffa00d05) : Colour (0xff7a0a04), dome.getCentreX(), dome.getBottom(), false));
    g.fillEllipse (dome);
    g.setColour (Colours::white.withAlpha (hi ? 0.45f : 0.3f));
    g.fillEllipse (dome.reduced (dome.getWidth() * 0.22f, dome.getHeight() * 0.3f).withY (dome.getY() + dome.getHeight() * 0.08f));
    g.setColour (Colours::white); g.setFont (font (on ? 10.0f : 11.0f));
    g.drawText (on ? tr ("TOO LATE", "ZU SPÄT") : "PUSH", dome.translated (0, dome.getHeight() * 0.08f), Justification::centred);
}

DontPushPanel::DontPushPanel (KMVocalPushProcessor& p) : button (p.apvts), amount (p.apvts, pid::burpAmt, tr ("INTENSITY", "INTENSITÄT"))
{
    addAndMakeVisible (button); addAndMakeVisible (amount);
    setSize (260, 210);
}
void DontPushPanel::paint (Graphics& g)
{
    g.setColour (Colour (0xffff3b2a)); g.setFont (font (13.0f));
    g.drawText (tr ("\xe2\x9a\xa0  DON'T PUSH  \xe2\x9a\xa0", "\xe2\x9a\xa0  NICHT DRÜCKEN  \xe2\x9a\xa0"), getLocalBounds().removeFromTop (26), Justification::centred);
    g.setColour (Colours::white.withAlpha (0.55f)); g.setFont (font (9.0f, false));
    g.drawText (tr ("Seriously. Don't.", "Wirklich nicht."), Rectangle<int> (0, 22, getWidth(), 12), Justification::centred);
}
void DontPushPanel::resized()
{
    button.setBounds (getWidth() / 2 - 55, 38, 110, 110);
    amount.setBounds (14, 160, getWidth() - 28, 34);
}

bool FistButton::active() const { return proc.apvts.getRawParameterValue (pid::burpOn)->load() > 0.5f; }
void FistButton::paint (Graphics& g)
{
    // geballte Faust (Vorderansicht): kurze, breite eingerollte Finger, Daumen quer davor, Handgelenk unten
    const float sc = 1.0f - 0.16f * press;                                  // Klick-Animation: kurz zusammenziehen
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    r = r.withSizeKeepingCentre (r.getWidth() * sc, r.getHeight() * sc);
    const float u = jmin (r.getWidth(), r.getHeight()) / 100.0f;
    const float ox = r.getCentreX() - 50.0f * u, oy = r.getCentreY() - 50.0f * u;
    auto R = [&] (float x0, float y0, float x1, float y1) { return Rectangle<float> (ox + x0 * u, oy + y0 * u, (x1 - x0) * u, (y1 - y0) * u); };
    const bool on = active();
    const float glow = on ? 0.5f + 0.5f * std::sin (ph * MathConstants<float>::twoPi * 1.5f) : 0.0f;
    if (on) { g.setColour (col::red.withAlpha (0.28f * glow)); g.fillEllipse (r.expanded (2.0f)); }
    const ColourGradient grad (col::gold.brighter (hover ? 0.25f : 0.0f), r.getX(), r.getY(), col::red.brighter (hover ? 0.2f : 0.0f), r.getRight(), r.getBottom(), false);
    const Colour edge = th().bg;
    auto part = [&] (Rectangle<float> b, float rad)
    {
        Path p; p.addRoundedRectangle (b, rad * u);
        g.setGradientFill (grad); g.fillPath (p);
        g.setColour (edge); g.strokePath (p, PathStrokeType (3.0f * u));
    };
    part (R (30, 80, 72, 97), 3);                       // Handgelenk
    part (R (18, 40, 86, 86), 18);                      // Faust
    const float tops[4] = { 26, 22, 23, 28 };
    for (int i = 0; i < 4; ++i) part (R (18 + i * 17.0f, tops[i], 18 + i * 17.0f + 17.5f, tops[i] + 30), 8.5f);   // Finger
    part (R (8, 52, 60, 68), 8);                        // Daumen
}
void FistButton::mouseDown (const MouseEvent&)
{
    press = 1.0f; repaint();
    const double now = Time::getMillisecondCounterHiRes() * 0.001;
    clicks[0] = clicks[1]; clicks[1] = clicks[2]; clicks[2] = now;
    if (clicks[2] - clicks[0] > 1.2) return;
    clicks = { -10.0, -10.0, -10.0 };
    openGadget();
}
void FistButton::openGadget()
{
    if (overlay != nullptr) return;
    auto* top = getTopLevelComponent();
    if (top == nullptr) return;
    SafePointer<FistButton> safe (this);
    overlay = std::make_unique<SecretOverlay> (*top, proc, [safe]
    {
        MessageManager::callAsync ([safe] { if (safe != nullptr) safe->overlay.reset(); });
    });
    top->addAndMakeVisible (*overlay);
    overlay->toFront (true);
}

//==============================================================================
SecretOverlay::SecretOverlay (Component& host, KMVocalPushProcessor& p, std::function<void()> onClose)
    : proc (p), closeFn (std::move (onClose))
{
    setBounds (host.getLocalBounds());
    // unscharfer Hintergrund: Bild des Plugins klein rechnen und weich wieder hochskalieren
    auto snap = host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f);
    const int w = jmax (8, snap.getWidth() / 10), h = jmax (8, snap.getHeight() / 10);
    juce::Image small (Image::ARGB, w, h, true);
    { Graphics sg (small); sg.setImageResamplingQuality (Graphics::highResamplingQuality); sg.drawImage (snap, 0, 0, w, h, 0, 0, snap.getWidth(), snap.getHeight()); }
    juce::Image mid (Image::ARGB, w * 3, h * 3, true);
    { Graphics mg (mid); mg.setImageResamplingQuality (Graphics::highResamplingQuality); mg.drawImage (small, 0, 0, w * 3, h * 3, 0, 0, w, h); }
    blurred = mid;
    for (auto* b : { &yes, &no }) addAndMakeVisible (*b);
    yes.onClick = [this] { showGadget(); };
    no.onClick = [this] { if (closeFn) closeFn(); };
    resized();
}
void SecretOverlay::showGadget()
{
    gadget = true;
    yes.setVisible (false); no.setVisible (false);
    panel = std::make_unique<DontPushPanel> (proc);
    addAndMakeVisible (*panel);
    resized(); repaint();
}
void SecretOverlay::resized()
{
    // deutlich größer dargestellt (Panel wird hochskaliert, damit alles mitwächst)
    const float sc = jlimit (1.0f, 1.7f, jmin (getWidth() / 560.0f, getHeight() / 440.0f));
    const int cw = gadget ? roundToInt (300 * sc) : 520, ch = gadget ? roundToInt (250 * sc) : 230;
    card = Rectangle<int> (cw, ch).withCentre (getLocalBounds().getCentre());
    if (panel != nullptr)
    {
        panel->setBounds (0, 0, 260, 210);
        const auto c = card.getCentre().toFloat();
        panel->setTransform (AffineTransform::scale (sc).translated (c.x - 130.0f * sc, c.y - 105.0f * sc));
    }
    auto br = card.reduced (30).removeFromBottom (48);
    no.setBounds (br.removeFromRight (170)); br.removeFromRight (16); yes.setBounds (br.removeFromRight (170));
}
void SecretOverlay::paint (Graphics& g)
{
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (blurred, getLocalBounds().toFloat());
    g.fillAll (Colours::black.withAlpha (0.45f));
    g.setColour (Colour (0xf0181a20)); g.fillRoundedRectangle (card.toFloat(), 12.0f);
    g.setColour (Colour (0xffff3b2a).withAlpha (0.6f)); g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 12.0f, 1.2f);
    if (! gadget)
    {
        g.setColour (Colours::white); g.setFont (font (22.0f));
        g.drawText ("KieseMusic Vocal Mix Designer", card.withHeight (56).translated (0, 22), Justification::centred);
        g.setColour (Colours::white.withAlpha (0.85f)); g.setFont (font (18.0f, false));
        g.drawText (tr ("Are you sure you want this?", "Bist du dir sicher, dass du das willst?"), card.withHeight (40).translated (0, 84), Justification::centred);
    }
}
void SecretOverlay::mouseDown (const MouseEvent& e)
{
    if (! card.contains (e.getPosition()) && closeFn) closeFn();     // Klick daneben = schließen
}

//==============================================================================
void ThemeButton::paintButton (Graphics& g, bool hi, bool)
{
    const auto& t = th();
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (t.well); g.fillEllipse (r);
    g.setColour (hi ? col::orange : t.wellBorder); g.drawEllipse (r, 1.0f);
    auto c = r.getCentre();
    if (darkFlag()) { g.setColour (col::gold); g.fillEllipse (c.x - 6, c.y - 6, 12, 12); g.setColour (Colour (0xff161a22)); g.fillEllipse (c.x - 2, c.y - 8, 11, 11); }
    else
    {
        g.setColour (col::orange); g.fillEllipse (c.x - 4.5f, c.y - 4.5f, 9, 9);
        for (int i = 0; i < 8; ++i)
        { const float a = i * MathConstants<float>::twoPi / 8; g.drawLine (c.x + std::sin (a) * 7, c.y - std::cos (a) * 7, c.x + std::sin (a) * 9.5f, c.y - std::cos (a) * 9.5f, 1.5f); }
    }
}

//==============================================================================
KMVocalPushEditor::Content::Content (KMVocalPushProcessor& p, kmui::LookAndFeel& l)
    : proc (p), lnf (l), chain (p), creative (p), harmony (p), hfxPage (p), chainBypass (p.apvts, pid::chainOn), creativeBypass (p.apvts, pid::creativeOn),
      harmonyBypass (p.apvts, pid::harmonyOn), hfxBypass (p.apvts, pid::hfxOn), fist (p),
      output (p.apvts, pid::output, tr ("OUTPUT", "AUSGANG"))
{
    logo = kmLogo();
    for (auto* c : std::initializer_list<Component*> { &chain, &creative, &harmony, &hfxPage, &pageChain, &pageCreative, &pageHarmony, &pageHfx, &chainBypass, &creativeBypass, &harmonyBypass, &hfxBypass, &fist, &themeBtn, &fontBtn, &output, &presetBox, &prev, &next, &save })
        addAndMakeVisible (c);
    pageChain.getProperties().set ("iconPad", 22); pageCreative.getProperties().set ("iconPad", 22); pageHarmony.getProperties().set ("iconPad", 22); pageHfx.getProperties().set ("iconPad", 22);
    harmonyBypass.setTooltip (tr ("HARMONY on/off (bypass)", "HARMONIE komplett an/aus (Umgehung)"));
    hfxBypass.setTooltip (tr ("HARMONIC FX on/off (bypass)", "HARMONIE-FX komplett an/aus (Umgehung)"));
    pageHarmony.onClick = [this] { showPage (2); };
    pageChain.setButtonText (tr ("VOCAL CHAIN", "GESANGSKETTE")); pageCreative.setButtonText (tr ("CREATIVE", "KREATIV"));
    pageHarmony.setButtonText (tr ("HARMONY", "HARMONIE")); pageHfx.setButtonText (tr ("HARMONIC FX", "HARMONIE-FX"));
    save.setButtonText (tr ("SAVE", "SICHERN"));
    pageHfx.onClick = [this] { showPage (3); };
    for (auto* b : { &langEn, &langDe })
    {
        addAndMakeVisible (b); b->setClickingTogglesState (false); b->getProperties().set ("small", true);
        b->onClick = [this, b]
        {
            const bool german = b == &langDe;
            if (german == kmlang::de()) return;
            kmlang::set (german);
            if (onLanguageChanged) onLanguageChanged();
        };
    }
    langEn.setToggleState (! kmlang::de(), dontSendNotification); langDe.setToggleState (kmlang::de(), dontSendNotification);
    langEn.setTooltip ("English"); langDe.setTooltip ("Deutsch");
    pageHfx.setTooltip (tr ("HARMONIC FX: harmonic delay and chord reverb", "HARMONIE-FX: Harmonie-Echo und Akkord-Hall"));
    chain.onOpenHfx = [this] { showPage (3); };
    chainBypass.setTooltip (tr ("VOCAL CHAIN on/off (bypass)", "GESANGSKETTE komplett an/aus (Umgehung)"));
    creativeBypass.setTooltip (tr ("CREATIVE on/off (bypass)", "KREATIV komplett an/aus (Umgehung)"));
    pageChain.onClick = [this] { showPage (0); };
    pageCreative.onClick = [this] { showPage (1); };
    themeBtn.onClick = [this] { toggleTheme(); };
    fontBtn.onClick = [this] { openFontSize(); };
    addChildComponent (fontPanel);
    addMouseListener (this, true);                     // Klick irgendwo daneben schließt das Schriftgrößen-Fenster
    setWantsKeyboardFocus (false);
    fontBtn.setTooltip (tr ("Text size", "Schriftgröße"));
    themeBtn.setTooltip (tr ("Light / Dark Mode", "Hell / Dunkel"));
    output.setTooltip (tr ("Overall level at the end of the chain (before the limiter). Drag = fine (Shift = extra fine), mouse wheel = 0.1 dB steps, click the number to type a value, double-click = 0 dB",
                           "Gesamtlautstärke am Ende der Kette (vor dem Limiter). Ziehen = fein (mit Shift extra fein), Mausrad = 0,1-dB-Schritte, Klick auf die Zahl = Wert eintippen, Doppelklick = 0 dB"));
    showPage (0);
    presetBox.setJustificationType (Justification::centred);
    presetBox.onChange = [this] { presetChosen(); };
    refreshPresets();
    prev.onClick = [this] { stepPreset (-1); };
    next.onClick = [this] { stepPreset (+1); };
    save.onClick = [this] { savePreset(); };
}

void KMVocalPushEditor::Content::showPage (int i)
{
    currentPage = i;
    chain.setVisible (i == 0); creative.setVisible (i == 1); harmony.setVisible (i == 2); hfxPage.setVisible (i == 3);
    pageHfx.setToggleState (i == 3, dontSendNotification);
    pageChain.setToggleState (i == 0, dontSendNotification);
    pageCreative.setToggleState (i == 1, dontSendNotification);
    pageHarmony.setToggleState (i == 2, dontSendNotification);
    chainBypass.getProperties().set ("onActive", i == 0); creativeBypass.getProperties().set ("onActive", i == 1); harmonyBypass.getProperties().set ("onActive", i == 2); hfxBypass.getProperties().set ("onActive", i == 3);
    chainBypass.repaint(); creativeBypass.repaint(); harmonyBypass.repaint(); hfxBypass.repaint();
}

void FontSizeButton::paintButton (Graphics& g, bool hi, bool)
{
    const auto& t = th();
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (open ? col::orange.withAlpha (0.18f) : t.well); g.fillEllipse (r);
    g.setColour (open || hi ? col::orange : t.wellBorder); g.drawEllipse (r, 1.0f);
    // feste Größe: der Knopf selbst wächst nicht mit
    auto f = [] (float h) { if (auto tf = kmui::uiFace (true)) return Font (FontOptions (tf).withHeight (h)); return Font (FontOptions (h, Font::bold)); };
    g.setColour (open ? col::orange : (darkFlag() ? col::label : t.text));
    g.setFont (f (10.0f)); g.drawText ("A", Rectangle<float> (r.getX() + 3, r.getY(), 10, r.getHeight() - 1), Justification::centredRight);
    g.setFont (f (15.0f)); g.drawText ("A", Rectangle<float> (r.getX() + 13.5f, r.getY(), 12, r.getHeight() - 1), Justification::centredLeft);
}

FontSizePanel::FontSizePanel (std::function<void (float, bool)> apply) : onApply (std::move (apply))
{
    smaller.setTooltip (tr ("5 % smaller", "5 % kleiner")); bigger.setTooltip (tr ("5 % bigger", "5 % größer"));
    smaller.onClick = [this] { step (-5); }; bigger.onClick = [this] { step (5); };
    smaller.getProperties().set ("fixedFont", 10.0); bigger.getProperties().set ("fixedFont", 15.0);
    slider.setSliderStyle (Slider::LinearHorizontal);
    slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    slider.setRange (kmui::kFontScaleMin * 100.0, kmui::kFontScaleMax * 100.0, 5.0);
    slider.setValue (std::round (kmui::fontScale() * 20.0f) * 5.0, dontSendNotification);
    slider.setDoubleClickReturnValue (true, 100.0);
    slider.setTooltip (tr ("Text size of the whole plugin. Double-click: normal (100 %)", "Schriftgröße im ganzen Plugin. Doppelklick: normal (100 %)"));
    slider.onValueChange = [this] { onApply ((float) slider.getValue() / 100.0f, ! slider.isMouseButtonDown()); repaint(); };
    slider.onDragEnd = [this] { onApply ((float) slider.getValue() / 100.0f, true); };
    for (auto* c : std::initializer_list<Component*> { &smaller, &bigger, &slider }) addAndMakeVisible (c);
    setSize (300, 66);
}
void FontSizePanel::sync() { slider.setValue (std::round (kmui::fontScale() * 20.0f) * 5.0, dontSendNotification); repaint(); }
void FontSizePanel::step (int d) { slider.setValue (jlimit (slider.getMinimum(), slider.getMaximum(), slider.getValue() + d), sendNotificationSync); }
void FontSizePanel::paint (Graphics& g)
{
    // eigene, deckende Glas-Fläche (liegt über der Seite)
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (darkFlag() ? Colour (0xff181b22) : Colour (0xfff7f8fb)); g.fillRoundedRectangle (r, 14.0f);
        g.setColour (darkFlag() ? Colours::white.withAlpha (0.16f) : Colours::black.withAlpha (0.10f)); g.drawRoundedRectangle (r, 14.0f, 1.0f);
    }
    // Überschrift und Prozent in fester Größe, damit das Fenster nicht mitwächst
    auto f = [] (float h, bool b) { if (auto tf = kmui::uiFace (b)) return Font (FontOptions (tf).withHeight (h)); return Font (FontOptions (h, b ? Font::bold : Font::plain)); };
    g.setColour (th().dim); g.setFont (f (11.0f, true));
    g.drawText (tr ("TEXT SIZE", "SCHRIFTGRÖSSE"), 14, 6, getWidth() - 28, 16, Justification::centredLeft);
    g.setColour (th().text); g.setFont (f (13.0f, true));
    g.drawText (String (roundToInt (slider.getValue())) + " %", getWidth() - 62, 28, 50, 28, Justification::centredRight);
}
void FontSizePanel::resized()
{
    smaller.setBounds (12, 30, 26, 24);
    bigger.setBounds (getWidth() - 100, 30, 30, 24);
    slider.setBounds (44, 28, getWidth() - 150, 28);
}

void KMVocalPushEditor::Content::applyFontScale (float s, bool save)
{
    s = jlimit (kmui::kFontScaleMin, kmui::kFontScaleMax, s);
    if (std::abs (s - kmui::fontScale()) > 1.0e-4f)
    {
        kmui::fontScale() = s;
        ++themeVersion();                                   // gecachte Seiten neu zeichnen
        if (auto* top = getParentComponent()) top->sendLookAndFeelChange();
        repaint();
    }
    if (save) KMVocalPushProcessor::saveFontScale (s);
}

// AA-Knopf: Fenster unter dem Knopf auf/zu (zu auch per Klick daneben oder Esc)
void KMVocalPushEditor::Content::openFontSize()
{
    showFontSize (! fontPanel.isVisible());
}
void KMVocalPushEditor::Content::showFontSize (bool show)
{
    if (show)
    {
        fontPanel.sync();
        fontPanel.setTopRightPosition (fontBtn.getRight() + 6, fontBtn.getBottom() + 8);
        fontPanel.toFront (false);
    }
    fontPanel.setVisible (show);
    fontBtn.open = show; fontBtn.repaint();
}
void KMVocalPushEditor::Content::mouseDown (const MouseEvent& e)
{
    if (! fontPanel.isVisible()) return;
    auto* c = e.eventComponent;
    if (c != &fontBtn && c != &fontPanel && ! fontPanel.isParentOf (c)) showFontSize (false);
}
bool KMVocalPushEditor::Content::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::escapeKey && fontPanel.isVisible()) { showFontSize (false); return true; }
    return false;
}

void KMVocalPushEditor::Content::toggleTheme()
{
    darkFlag() = ! darkFlag();
    ++themeVersion();
    proc.setDarkMode (darkFlag());
    lnf.applyTheme();
    if (auto* top = getParentComponent()) top->sendLookAndFeelChange();
    repaint();
}

void KMVocalPushEditor::Content::paint (Graphics& g)
{
    // Header-Fläche: wird nur gezeichnet, wo keine Seite liegt (Seiten decken alles ab, Header liegt darüber)
    ignoreUnused (g);
}

void KMVocalPushEditor::Content::resized()
{
    chain.setBounds (getLocalBounds());
    creative.setBounds (getLocalBounds());
    harmony.setBounds (getLocalBounds());
    hfxPage.setBounds (getLocalBounds());
    langDe.setBounds (getWidth() - 140, getHeight() - 22, 30, 18);
    langEn.setBounds (langDe.getX() - 32, getHeight() - 22, 30, 18);
    // Header (von links): Logo VOCAL MIX DESIGNER · Faust · 4 Reiter · Presets (kompakt) · OUTPUT · Theme
    int fistRight;
    {   // Faust direkt rechts neben dem Schrift-Logo
        const auto L = headerLogo();
        const int x = (int) std::ceil (L.x + L.title.width) + 12;
        fist.setBounds (x, 13, 30, 30);
        fistRight = x + 30;
    }
    themeBtn.setBounds (getWidth() - 46, 16, 28, 28);
    fontBtn.setBounds (themeBtn.getX() - 36, 16, 28, 28);
    int x = fistRight + 14;
    pageChain.setBounds (x, 16, 128, 28); x += 132;
    pageCreative.setBounds (x, 16, 112, 28); x += 116;
    pageHarmony.setBounds (x, 16, 112, 28); x += 116;
    pageHfx.setBounds (x, 16, 130, 28); x += 140;
    output.setBounds (fontBtn.getX() - 10 - 180, 16, 180, 28);
    auto bar = Rectangle<int> (x, 16, output.getX() - 12 - x, 28);
    prev.setBounds (bar.removeFromLeft (26));
    save.setBounds (bar.removeFromRight (46)); bar.removeFromRight (4);
    next.setBounds (bar.removeFromRight (26));
    presetBox.setBounds (bar.reduced (4, 0));
    // kleiner runder Bypass rechts im jeweiligen Seiten-Button
    chainBypass.setBounds (pageChain.getRight() - 24, pageChain.getY() + 5, 18, 18);
    creativeBypass.setBounds (pageCreative.getRight() - 24, pageCreative.getY() + 5, 18, 18);
    harmonyBypass.setBounds (pageHarmony.getRight() - 24, pageHarmony.getY() + 5, 18, 18);
    hfxBypass.setBounds (pageHfx.getRight() - 24, pageHfx.getY() + 5, 18, 18);
}

void KMVocalPushEditor::Content::tick()
{
    phase += 1.0f;
    if (chain.isVisible()) chain.tick (phase);
    if (creative.isVisible()) creative.tick (phase);
    harmony.tick (phase);
    hfxPage.tick (phase);
    fist.tick (phase);
}

void KMVocalPushEditor::Content::refreshPresets()
{
    presetBox.clear (dontSendNotification);
    const auto& fp = KMVocalPushProcessor::factoryPresets();
    String lastCat;
    for (int i = 0; i < (int) fp.size(); ++i)
    {
        if (fp[(size_t) i].category != lastCat) { presetBox.addSectionHeading (fp[(size_t) i].category); lastCat = fp[(size_t) i].category; }
        presetBox.addItem (fp[(size_t) i].name, i + 1);
    }
    userFiles = KMVocalPushProcessor::userPresetFolder().findChildFiles (File::findFiles, false, "*.kmpreset");
    userFiles.sort();
    if (! userFiles.isEmpty())
    {
        presetBox.addSectionHeading (tr ("USER", "EIGENE"));
        for (int i = 0; i < userFiles.size(); ++i) presetBox.addItem (userFiles[i].getFileNameWithoutExtension(), 1000 + i);
    }
    presetBox.addSeparator();
    presetBox.addItem (tr ("IMPORT PRESET …", "VORLAGE IMPORTIEREN …"), 9000);
    presetBox.setText (tr ("PRESETS", "VORLAGEN"), dontSendNotification);
}

void KMVocalPushEditor::Content::presetChosen()
{
    const int id = presetBox.getSelectedId();
    if (id == 9000) { presetBox.setText (tr ("PRESETS", "VORLAGEN"), dontSendNotification); importPresets(); return; }
    if (id >= 1000) proc.loadUserPreset (userFiles[id - 1000]);
    else if (id >= 1) proc.setCurrentProgram (id - 1);
}

void KMVocalPushEditor::Content::stepPreset (int d)
{
    const int n = presetBox.getNumItems() - 1;       // letzter Eintrag = Import
    if (n <= 0) return;
    const int idx = presetBox.getSelectedItemIndex();
    presetBox.setSelectedItemIndex (idx < 0 ? 0 : (idx + d + n) % n, sendNotificationSync);
}

void KMVocalPushEditor::Content::importPresets()
{
    chooser = std::make_unique<FileChooser> (tr ("Import presets", "Vorlagen importieren"), File::getSpecialLocation (File::userDocumentsDirectory), "*.kmpreset;*.xml");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                          [this] (const FileChooser& fc)
                          {
                              const auto folder = KMVocalPushProcessor::userPresetFolder();
                              File first;
                              for (const auto& f : fc.getResults())
                              {
                                  if (! f.existsAsFile()) continue;
                                  // nur echte Vocal-Push-Presets übernehmen
                                  auto xml = XmlDocument::parse (f);
                                  if (xml == nullptr || ! xml->hasTagName (proc.apvts.state.getType())) continue;
                                  auto dest = folder.getChildFile (f.getFileNameWithoutExtension() + ".kmpreset");
                                  if (dest != f)
                                  {
                                      if (dest.existsAsFile()) dest = dest.getNonexistentSibling (true);
                                      if (! f.copyFileTo (dest)) continue;
                                  }
                                  if (first == File()) first = dest;
                              }
                              refreshPresets();
                              if (first != File() && proc.loadUserPreset (first))
                                  presetBox.setText (first.getFileNameWithoutExtension(), dontSendNotification);
                              else if (! fc.getResults().isEmpty() && first == File())
                                  AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, tr ("Import", "Importieren"),
                                                                    tr ("The selected file is not a Vocal Mix Designer preset.", "Die gewählte Datei ist keine Vocal-Mix-Designer-Vorlage."));
                          });
}

void KMVocalPushEditor::Content::savePreset()
{
    chooser = std::make_unique<FileChooser> (tr ("Save preset", "Vorlage speichern"), KMVocalPushProcessor::userPresetFolder().getChildFile (tr ("My Preset.kmpreset", "Meine Vorlage.kmpreset")), "*.kmpreset");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == File()) return;
                              f = f.withFileExtension ("kmpreset");
                              if (proc.saveUserPreset (f)) { refreshPresets(); presetBox.setText (f.getFileNameWithoutExtension(), dontSendNotification); }
                          });
}

//==============================================================================
KMVocalPushEditor::KMVocalPushEditor (KMVocalPushProcessor& p)
    : AudioProcessorEditor (&p),
     #if JucePlugin_Enable_ARA
      AudioProcessorEditorARAExtension (&p),
     #endif
      content (std::make_unique<Content> (p, lnf))
{
    darkFlag() = p.isDarkMode();
    kmui::fontScale() = KMVocalPushProcessor::savedFontScale();
    ++themeVersion();
    lnf.applyTheme();
    setLookAndFeel (&lnf);
    addAndMakeVisible (*content);
    content->setSize (W, H);
    content->onLanguageChanged = [sp = Component::SafePointer<KMVocalPushEditor> (this)] { MessageManager::callAsync ([sp] { if (sp != nullptr) sp->rebuildContent(); }); };
    setResizable (true, true);
    setResizeLimits (W / 2, H / 2, W * 3 / 2, H * 3 / 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) W / H);
    setSize (W * 85 / 100, H * 85 / 100);
    startTimerHz (30);
   #if KM_SHOT_BUILD
    // Nur im Bildschirmfoto-Werkzeug (nie im Plugin): alle vier Seiten als PNG speichern und beenden
    if (! std::getenv ("KM_INTRO")) kmbrand::introShown() = true;
    if (const char* introDir = std::getenv ("KM_INTRO"))      // Start-Animation Bild für Bild (60 pro Sekunde)
    {
        auto sp = Component::SafePointer<KMVocalPushEditor> (this);
        const String dir (introDir);
        Timer::callAfterDelay (1500, [sp, dir]
        {
            if (sp == nullptr || sp->intro == nullptr) return;
            sp->setSize (W, H);
            const float sc = 1920.0f / (float) W;
            auto save = [&] (const String& name)
            {
                auto img = sp->createComponentSnapshot (sp->getLocalBounds(), true, sc);
                File f (File (dir).getChildFile (name)); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
            };
            auto* in = dynamic_cast<kmbrand::Intro*> (sp->intro.get());
            for (int i = 0; i <= 180; ++i) { in->setTimeForShot (jmin (2.999f, (float) i / 60.0f)); in->repaint(); save ("f" + String (i).paddedLeft ('0', 4) + ".png"); }
            sp->intro.reset(); kmbrand::introActive() = false; ++themeVersion(); sp->content->repaint();
            save ("ende.png");
            JUCEApplicationBase::quit();
        });
    }
    if (const char* outDir = std::getenv ("KM_SHOT"))
    {
        if (std::getenv ("KM_HFX")) content->showPage (3);    // HARMONIC FX sammelt seine Verläufe nur, solange die Seite sichtbar ist
        auto sp = Component::SafePointer<KMVocalPushEditor> (this);
        const String dir (outDir);
        Timer::callAfterDelay (std::getenv ("KM_SHOT_DELAY") ? atoi (std::getenv ("KM_SHOT_DELAY")) : 2500, [sp, dir]
        {
            if (sp == nullptr) return;
            sp->setSize (W, H);
            // Bühne für das Foto: vier Stimmen einschalten und verteilen
            const int slots[4] = { 0, 1, 8, 9 }; const float pans[4] = { -62.0f, -22.0f, 26.0f, 64.0f }, lvls[4] = { 70.0f, 95.0f, 85.0f, 60.0f };
            for (int k = 0; k < 4; ++k)
            {
                auto set = [&] (const String& id, float v) { if (auto* p = sp->content->proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
                set (pid::hOn (slots[k]), 1.0f); set (pid::hPan (slots[k]), pans[k]); set (pid::hLvl (slots[k]), lvls[k]);
            }
            for (int i = 0; i < 4; ++i)
            {
                sp->content->showPage (i);
                for (int k = 0; k < 20; ++k) sp->content->tick();
                auto img = sp->createComponentSnapshot (sp->getLocalBounds(), true, 1.0f);
                File (dir).getChildFile ("seite" + String (i + 1) + ".png").deleteFile();
                FileOutputStream os (File (dir).getChildFile ("seite" + String (i + 1) + ".png"));
                PNGImageFormat().writeImageToStream (img, os);
            }
            {   // zusätzlich: Seite 1 mit offenem Schriftgrößen-Fenster
                sp->content->showPage (0); sp->content->showFontSize (true);
                auto img = sp->createComponentSnapshot (sp->getLocalBounds(), true, 1.0f);
                File (dir).getChildFile ("panel.png").deleteFile();
                FileOutputStream os (File (dir).getChildFile ("panel.png"));
                PNGImageFormat().writeImageToStream (img, os);
            }
            if (std::getenv ("KM_EQSHOT"))      // MANUAL EQ mit ein paar Bändern öffnen und nach 3 s fotografieren
            {
                auto& ap = sp->content->proc.apvts;
                auto set = [&] (const String& id, float v) { if (auto* p = ap.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); };
                struct B { int t; float f, g, q; int sl; float dr; };
                const B bs[5] = { { 3, 90, 0, 0.71f, 3, 0 }, { 0, 240, 2.5f, 0.9f, 3, 0 }, { 0, 520, -3.0f, 2.2f, 3, 0 }, { 0, 3200, -2.0f, 1.4f, 3, -6 }, { 2, 9000, 3.5f, 0.71f, 3, 0 } };
                for (int i = 0; i < 5; ++i)
                {
                    set (pid::eqB (i, "Type"), (float) bs[i].t); set (pid::eqB (i, "Freq"), bs[i].f); set (pid::eqB (i, "Gain"), bs[i].g);
                    set (pid::eqB (i, "Q"), bs[i].q); set (pid::eqB (i, "Slope"), (float) bs[i].sl); set (pid::eqB (i, "DynR"), bs[i].dr); set (pid::eqB (i, "Mode"), bs[i].dr != 0 ? 2.0f : 0.0f); set (pid::eqB (i, "On"), 1.0f);
                }
                sp->content->showPage (0);
                sp->content->chain.openEq();
                Timer::callAfterDelay (3000, [sp, dir]
                {
                    if (sp == nullptr) return;
                    if (auto* w = dynamic_cast<kmeq::EqWindow*> (sp->content->chain.eqWindow.get())) { w->selectForShot (3); if (std::getenv ("KM_EQLEARN")) w->learnForShot(); }
                    Timer::callAfterDelay (std::getenv ("KM_EQLEARN") ? 40000 : 300, [sp, dir]
                    {
                        if (sp == nullptr) return;
                        auto img = sp->createComponentSnapshot (sp->getLocalBounds(), true, 1.0f);
                        File f (File (dir).getChildFile ("eq.png")); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
                        JUCEApplicationBase::quit();
                    });
                });
                return;
            }
            JUCEApplicationBase::quit();
        });
    }
   #endif
    if (! kmbrand::introShown())
    {   // Start-Animation wie im Session Director: Name baut sich auf und fliegt ins Logo oben links
        auto sp = Component::SafePointer<KMVocalPushEditor> (this);
        intro = std::make_unique<kmbrand::Intro> (
            [sp] { const float s = sp != nullptr ? (float) sp->getWidth() / W : 1.0f; return kmbrand::logoLayout (18.0f * s, 9.0f * s, 1.3f * s); },
            [sp]
            {
                if (sp == nullptr) return;
                sp->intro.reset();
                ++themeVersion();                 // Kopfzeilen neu zeichnen – jetzt mit Logo
                if (sp->content) sp->content->repaint();
            });
        ++themeVersion();
        addAndMakeVisible (*intro);
        intro->setBounds (getLocalBounds());
        intro->toFront (true);
    }
}

KMVocalPushEditor::~KMVocalPushEditor() { stopTimer(); intro.reset(); kmbrand::introActive() = false; setLookAndFeel (nullptr); }

void KMVocalPushEditor::resized()
{
    content->setTransform (AffineTransform::scale ((float) getWidth() / W, (float) getHeight() / H));
    if (intro) { intro->setBounds (getLocalBounds()); intro->toFront (false); }
}

void KMVocalPushEditor::timerCallback() { if (content) content->tick(); }

// Sprache gewechselt: Oberfläche neu aufbauen (alle Werte liegen im Plugin, es geht nichts verloren)
void KMVocalPushEditor::rebuildContent()
{
    const int page = content ? content->currentPage : 0;
    auto& p = static_cast<KMVocalPushProcessor&> (processor);
    removeChildComponent (content.get());
    content.reset();
    content = std::make_unique<Content> (p, lnf);
    addAndMakeVisible (*content);
    content->setSize (W, H);
    content->onLanguageChanged = [sp = Component::SafePointer<KMVocalPushEditor> (this)] { MessageManager::callAsync ([sp] { if (sp != nullptr) sp->rebuildContent(); }); };
    content->showPage (page);
    resized();
}

//==============================================================================
// HARMONY
//==============================================================================
static const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static void setParamGesture (KMVocalPushProcessor& p, const String& id, float value)
{
    if (auto* prm = p.apvts.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        prm->endChangeGesture();
    }
}
// Jede Stimme hat ihre eigene, gedeckte Grundfarbe (oben Frauen, unten Männer) – Kachel, Name und Figur
static Colour voiceColour (int slot)
{
    static const uint32 pal[14] = {
        0xffe0b45a,   // Frauen-Reihe: Gold
        0xffd98c8c,   //   Altrosa
        0xffb59ad8,   //   Lavendel
        0xffe6a072,   //   Apricot
        0xffd2c48a,   //   Sand (Sonderstimmen ab hier)
        0xff8fcbb4,   //   Mint
        0xffe89ab8,   //   Rosé
        0xffe08a3c,   // Männer-Reihe: Orange
        0xff6fb4c8,   //   Petrol
        0xff8fbb7c,   //   Salbei
        0xff8297d8,   //   Schieferblau
        0xffa3abb8,   //   Grau-Blau (Sonderstimmen ab hier)
        0xffc49a6c,   //   Bronze
        0xff7fc8dc }; //   Himmelblau
    return Colour (pal[jlimit (0, 11, slot)]);
}

static String displayName (const String& n)
{
    // "female1" -> "Female 1"
    String s = n.replaceCharacter ('_', ' ');
    int i = s.length(); while (i > 0 && CharacterFunctions::isDigit (s[i - 1])) --i;
    if (i > 0 && i < s.length() && s[i - 1] != ' ') s = s.substring (0, i) + " " + s.substring (i);
    // jedes Wort groß: "female child" -> "Female Child", "male stadium" -> "Male Stadium"
    StringArray w; w.addTokens (s, " ", ""); w.removeEmptyStrings();
    for (auto& x : w) x = x.substring (0, 1).toUpperCase() + x.substring (1);
    {   // neue Sonderstimmen: eigene kurze Namen
        const String all = w.joinIntoString (" ").toLowerCase();
        if (all.contains ("pop choir") || all.contains ("popchoir")) return tr ("Pop Choir", "Pop-Chor");
        if (all.contains ("whisper")) return tr ("Whisper", "Flüstern");
    }
    if (kmlang::de() && w.size() >= 1)
    {   // deutsche Namen: Female -> Sängerin, Male -> Sänger, Sonderstimmen mit eigenem Namen
        const bool fem = w[0].equalsIgnoreCase ("female"), mal = w[0].equalsIgnoreCase ("male");
        if (fem || mal)
        {
            const String rest = w.size() > 1 ? w[1].toLowerCase() : String();
            const String all = w.joinIntoString (" ").toLowerCase();
            if (all.contains ("choir") || all.contains ("chor")) return "Kinderchor";
            if (all.contains ("boy") || all.contains ("junge")) return "Junge";
            if (rest == "child" || rest == "kind") return fem ? String::fromUTF8 ("Mädchen") : String ("Junge");
            if (rest == "stadium" || rest == "stadion") return "Stadion";
            w.set (0, fem ? String::fromUTF8 ("Sängerin") : String::fromUTF8 ("Sänger"));
        }
    }
    if (! kmlang::de())
    {   // kurze englische Namen für die Sonderstimmen
        const String all = w.joinIntoString (" ").toLowerCase();
        if (all.contains ("childrens choir") || all.contains ("children choir")) return "Kids Choir";
        if (all.contains ("little boy") || all.contains ("boy")) return "Boy";
        if (all.endsWith (" child")) return all.startsWith ("female") ? "Girl" : "Boy";
        if (all.contains ("stadium")) return "Stadium";
    }
    // eigene Stimme: "male_Kiese" -> "Male - Kiese"
    if (w.size() == 2 && w[1].equalsIgnoreCase ("kiese")) return "Kiese";
    return w.joinIntoString (" ");
}

//------------------------------------------------------------------------------
void HarmonyStage::update (const StringArray& n, float phase)
{
    names = n; ph = phase; hint = proc.harmonyError();
    for (int i = 0; i < km::harmony::kSlots; ++i)
    {
        const float v = proc.harmony.status.level[(size_t) i].load();
        lvl[(size_t) i] = jmax (v, lvl[(size_t) i] * 0.9f);
    }
    repaint();
}

// Bühnengeometrie: hinten (Pegel 0 %) bis vorne (Pegel 100 %), Breite wächst nach vorne (Perspektive)
float HarmonyStage::depthY (float depth) const
{
    const auto r = getLocalBounds().toFloat();
    const float back = r.getY() + r.getHeight() * 0.50f, front = r.getBottom() - 34.0f;
    return back + (front - back) * jlimit (0.0f, 1.0f, depth);
}
float HarmonyStage::halfWidth (float depth) const
{
    // folgt dem Bühnenrand (Trapez): ganz zur Seite = immer am Rand, egal ob vorne oder hinten
    const auto r = getLocalBounds().toFloat();
    const float floorY = r.getY() + r.getHeight() * 0.42f;
    const float y = depthY (depth);
    const float t = jlimit (0.0f, 1.0f, (y - floorY) / (r.getBottom() - floorY));
    const float floorHalf = r.getWidth() * (0.38f + 0.12f * t);
    const float curtainInner = r.getWidth() * 0.5f - 34.0f;
    const float sc = 0.72f + 0.38f * jlimit (0.0f, 1.0f, depth);
    return jmin (floorHalf, curtainInner) - 30.0f * sc;
}
float HarmonyStage::figureScale (int slot) const { return 0.72f + 0.38f * param (proc, pid::hLvl (slot)) / 100.0f; }

Point<float> HarmonyStage::figurePos (int slot) const
{
    const auto r = getLocalBounds().toFloat();
    const float depth = param (proc, pid::hLvl (slot)) / 100.0f;
    const float pan = param (proc, pid::hPan (slot)) / 100.0f;
    return { r.getCentreX() + pan * halfWidth (depth), depthY (depth) };
}

int HarmonyStage::hit (Point<float> p) const
{
    int best = -1; float bd = 1e9f;
    for (int i = km::harmony::kVisible - 1; i >= 0; --i)
    {
        if (names[i].isEmpty() || param (proc, pid::hOn (i)) < 0.5f) continue;
        const auto f = figurePos (i); const float sc = figureScale (i);
        const Rectangle<float> box (f.x - 26 * sc, f.y - 92 * sc, 52 * sc, 104 * sc);
        if (box.contains (p)) { const float d = std::abs (p.x - f.x); if (d < bd) { bd = d; best = i; } }
    }
    return best;
}

void HarmonyStage::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    // Bühne: dunkler Raum, Bühnenboden in Perspektive, Lichtkegel
    g.setColour (col::screen); g.fillRoundedRectangle (r, 14.0f);
    Graphics::ScopedSaveState ss (g);
    Path clip; clip.addRoundedRectangle (r, 14.0f); g.reduceClipRegion (clip);
    const float floorY = r.getY() + r.getHeight() * 0.42f;
    Path floor;
    floor.startNewSubPath (r.getX() + r.getWidth() * 0.12f, floorY);
    floor.lineTo (r.getRight() - r.getWidth() * 0.12f, floorY);
    floor.lineTo (r.getRight(), r.getBottom()); floor.lineTo (r.getX(), r.getBottom()); floor.closeSubPath();
    g.setGradientFill (ColourGradient (Colour (0xff1a1510), 0, floorY, Colour (0xff2a1c10), 0, r.getBottom(), false));
    g.fillPath (floor);
    g.setColour (col::orange.withAlpha (0.25f));
    for (int k = 1; k < 6; ++k)
    {
        const float t = k / 6.0f, yy = floorY + (r.getBottom() - floorY) * t * t;
        g.drawHorizontalLine ((int) yy, r.getX(), r.getRight());
    }
    // Vorhang links/rechts
    for (int side = 0; side < 2; ++side)
    {
        Rectangle<float> cur (side == 0 ? r.getX() : r.getRight() - 34, r.getY(), 34, r.getHeight());
        g.setGradientFill (ColourGradient (Colour (0xff5a0a0a), cur.getX(), 0, Colour (0xff220404), cur.getRight(), 0, false));
        g.fillRect (cur);
        g.setColour (Colours::black.withAlpha (0.35f));
        for (int k = 0; k < 4; ++k) g.drawVerticalLine ((int) (cur.getX() + 5 + k * 8), cur.getY(), cur.getBottom());
    }
    // Panorama-Skala
    g.setColour (col::sDim); g.setFont (font (9.0f));
    const float sx0 = r.getCentreX() - (r.getWidth() * 0.5f - 60.0f), sx1 = r.getCentreX() + (r.getWidth() * 0.5f - 60.0f);
    g.drawText ("L", Rectangle<float> (sx0 - 10, r.getBottom() - 18, 20, 14), Justification::centred);
    g.drawText ("C", Rectangle<float> (r.getCentreX() - 10, r.getBottom() - 18, 20, 14), Justification::centred);
    g.drawText ("R", Rectangle<float> (sx1 - 10, r.getBottom() - 18, 20, 14), Justification::centred);

    bool any = false;
    // hinten -> vorne zeichnen (vorne steht vor hinten)
    std::array<int, km::harmony::kVisible> ord {}; for (int i = 0; i < km::harmony::kVisible; ++i) ord[(size_t) i] = i;
    std::stable_sort (ord.begin(), ord.end(), [this] (int a, int b) { return param (proc, pid::hLvl (a)) < param (proc, pid::hLvl (b)); });
    for (int i : ord)
    {
        if (names[i].isEmpty() || param (proc, pid::hOn (i)) < 0.5f) continue;
        any = true;
        const auto f = figurePos (i); const float sc = figureScale (i);
        const bool fem = proc.slotIsFemale (i);
        const float lv = jlimit (0.0f, 1.0f, lvl[(size_t) i] * 4.0f);
        const Colour c = voiceColour (i);
        // Lichtkegel (pulsiert mit dem Gesang)
        Path cone;
        cone.startNewSubPath (f.x - 8, r.getY()); cone.lineTo (f.x + 8, r.getY());
        cone.lineTo (f.x + 44 * sc, f.y + 10 * sc); cone.lineTo (f.x - 44 * sc, f.y + 10 * sc); cone.closeSubPath();
        g.setGradientFill (ColourGradient (c.withAlpha (0.05f + 0.22f * lv), f.x, r.getY(), c.withAlpha (0.0f), f.x, f.y + 10, false));
        g.fillPath (cone);
        g.setColour (c.withAlpha (0.12f + 0.25f * lv));
        g.fillEllipse (f.x - 40 * sc, f.y + 2 * sc, 80 * sc, 14 * sc);
        // Figur: Kopf, Körper, Mikrofon
        const float bob = std::sin (ph * 0.12f + i) * 1.2f * lv;
        const Colour body = i == selected ? c.brighter (0.45f) : c;
        g.setColour (Colours::black.withAlpha (0.5f));
        g.fillEllipse (f.x - 18 * sc, f.y + 3 * sc, 36 * sc, 8 * sc);
        // Figurentyp aus dem Namen: Kind, Stadionchor, Kiese (Cap + Tattoos), sonst Frau / Mann
        const String lo = names[i].toLowerCase();
        const int special = i == proc.choirSlot() ? 2 : proc.slotKind (i) == km::harmony::vkWhisper ? 3 : 0;
        const bool kids = lo.contains ("child") || lo.contains ("kind") || lo.contains ("boy") || lo.contains ("junge");
        const int kind = kids && (lo.contains ("choir") || lo.contains ("chor")) ? 4
                       : (lo.contains ("boy") || lo.contains ("junge") || (kids && ! fem)) ? 5
                       : kids ? 1 : (lo.contains ("stadium") || lo.contains ("stadion")) ? 2 : lo.contains ("kiese") ? 3 : 0;
        // eine Person zeichnen (gleicher Stil für alle): x = Mitte, y = Boden, s = Größe
        auto person = [&] (float x, float y, float s, bool female, Colour bc, bool cap, bool tattoo, bool child)
        {
            Path b;
            if (female)
            {   // Kleid
                b.startNewSubPath (x - 9 * s, y - 58 * s + bob); b.lineTo (x + 9 * s, y - 58 * s + bob);
                b.lineTo (x + 20 * s, y); b.lineTo (x - 20 * s, y); b.closeSubPath();
            }
            else
            {
                b.addRoundedRectangle (x - 13 * s, y - 60 * s + bob, 26 * s, 40 * s, 6 * s);
                b.addRoundedRectangle (x - 11 * s, y - 24 * s + bob, 9 * s, 24 * s - bob, 3 * s);
                b.addRoundedRectangle (x + 2 * s, y - 24 * s + bob, 9 * s, 24 * s - bob, 3 * s);
            }
            g.setGradientFill (ColourGradient (bc, x, y - 60 * s, bc.darker (0.6f), x, y, false));
            g.fillPath (b);
            if (tattoo)
            {   // Arme mit Tattoos
                for (int side : { -1, 1 })
                {
                    const float ax = x + side * 17 * s;
                    Rectangle<float> arm (ax - 4 * s, y - 57 * s + bob, 8 * s, 30 * s);
                    g.setColour (bc.brighter (0.15f)); g.fillRoundedRectangle (arm, 3.5f * s);
                    g.setColour (bc.darker (0.85f).withAlpha (0.9f));
                    Path tt;
                    for (int k = 0; k < 3; ++k)
                    {
                        const float ty = arm.getY() + (7 + 7 * k) * s;
                        tt.startNewSubPath (arm.getX() + 1.2f * s, ty); tt.quadraticTo (ax, ty + (k % 2 ? -3.0f : 3.0f) * s, arm.getRight() - 1.2f * s, ty);
                    }
                    g.strokePath (tt, PathStrokeType (1.1f * s));
                    g.fillEllipse (ax - 1.6f * s, arm.getY() + 3 * s, 3.2f * s, 3.2f * s);
                }
            }
            g.setColour (bc);
            g.fillEllipse (x - 10 * s, y - 82 * s + bob, 20 * s, 20 * s);
            if (female)
            {
                g.setColour (bc.darker (0.5f)); g.fillEllipse (x - 12 * s, y - 84 * s + bob, 24 * s, 12 * s);
                if (child)
                {   // zwei abstehende Zöpfe mit Haargummis
                    for (int sd : { -1, 1 })
                    {
                        const float zx = x + sd * 11 * s, zy = y - 78 * s + bob;
                        Path z; z.startNewSubPath (zx, zy);
                        z.cubicTo (zx + sd * 8 * s, zy + 1 * s, zx + sd * 10 * s, zy + 9 * s, zx + sd * 7 * s, zy + 16 * s);
                        g.strokePath (z, PathStrokeType (5.0f * s, PathStrokeType::curved, PathStrokeType::rounded));
                        g.fillEllipse (zx + sd * 7 * s - 3.2f * s, zy + 14 * s, 6.4f * s, 6.4f * s);
                        g.setColour (Colour (0xffff7fa6)); g.fillEllipse (zx + sd * 3.5f * s - 2.2f * s, zy - 0.5f * s, 4.4f * s, 4.4f * s);
                        g.setColour (bc.darker (0.5f));
                    }
                }
            }
            if (! female && child)
            {   // Junge: Streifen-Shirt und strubbelige Haare mit Wirbel
                g.setColour (bc.brighter (0.55f).withAlpha (0.8f));
                for (int k = 0; k < 3; ++k) g.fillRect (x - 13 * s, y - 52 * s + bob + k * 9 * s, 26 * s, 3.2f * s);
                g.setColour (bc.darker (0.6f));
                g.fillEllipse (x - 11 * s, y - 85 * s + bob, 22 * s, 11 * s);
                Path tuft;
                for (int k = 0; k < 4; ++k)
                {
                    const float tx0 = x - 9 * s + k * 5.5f * s;
                    tuft.addTriangle (tx0, y - 80 * s + bob, tx0 + 5 * s, y - 80 * s + bob, tx0 + (k % 2 ? 1.0f : 4.0f) * s, y - 89 * s + bob);
                }
                g.fillPath (tuft);
            }
            if (cap)
            {   // Cap mit Schirm nach vorne
                g.setColour (bc.darker (0.75f));
                Path cp; cp.addPieSegment (x - 11 * s, y - 85 * s + bob, 22 * s, 18 * s, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, 0.0f);
                g.fillPath (cp);
                g.fillRoundedRectangle (x - 2 * s, y - 77.5f * s + bob, 15 * s, 3.2f * s, 1.5f * s);
            }
        };
        if (special == 2)
        {   // POP CHOIR: fünf Sänger in zwei Reihen (hinten drei, vorne zwei), Notenmappen
            const float s2 = sc * 0.62f;
            for (int k = 0; k < 3; ++k) person (f.x + (k - 1) * 20 * sc, f.y - 9 * sc, s2 * 0.92f, k != 1, body.darker (0.35f), false, false, false);
            for (int k = 0; k < 2; ++k)
            {
                const float px = f.x + (k == 0 ? -10.0f : 10.0f) * sc;
                person (px, f.y, s2, k == 0, body, false, false, false);
                g.setColour (Colour (0xff1c1c22)); g.fillRoundedRectangle (px - 7 * s2, f.y - 46 * s2 + bob, 14 * s2, 10 * s2, 1.5f * s2);   // Notenmappe
            }
        }
        else if (special == 3)
        {   // FLÜSTERN: Sängerin hält die Hand seitlich an den Mund, daneben eine Sprechblase "psst…"
            person (f.x, f.y, sc, fem, body, false, false, false);
            const float hy = f.y - 72 * sc + bob;
            // Arm vom Körper hoch zum Mund, Hand als gewölbte Muschel rechts neben dem Mund
            g.setColour (body.brighter (0.2f));
            Path arm; arm.startNewSubPath (f.x + 7 * sc, f.y - 54 * sc + bob); arm.quadraticTo (f.x + 16 * sc, f.y - 60 * sc + bob, f.x + 12 * sc, hy + 2 * sc);
            g.strokePath (arm, PathStrokeType (4.5f * sc, PathStrokeType::curved, PathStrokeType::rounded));
            Path hand; hand.addCentredArc (f.x + 9 * sc, hy, 5.5f * sc, 7 * sc, 0.0f, 0.15f * MathConstants<float>::pi, 0.85f * MathConstants<float>::pi, true);
            g.strokePath (hand, PathStrokeType (3.2f * sc, PathStrokeType::curved, PathStrokeType::rounded));
            // Sprechblase oben rechts
            const float bw = 46 * sc, bh = 20 * sc, bx = f.x + 15 * sc, by = hy - 30 * sc;
            g.setColour (Colours::white.withAlpha (0.85f + 0.15f * lv));
            Path bub; bub.addRoundedRectangle (bx, by, bw, bh, 9 * sc);
            bub.addTriangle (bx + 6 * sc, by + bh - 1, bx + 15 * sc, by + bh - 1, bx + 2 * sc, by + bh + 8 * sc);
            g.fillPath (bub);
            g.setColour (Colour (0xff2a2030)); g.setFont (Font (FontOptions (12.0f * sc, Font::italic | Font::bold)));
            g.drawText (String::fromUTF8 ("psst…"), Rectangle<float> (bx, by, bw, bh), Justification::centred);
        }
        else if (kind == 2)
        {   // Stadionchor: drei Männer dicht beieinander (zwei leicht dahinter)
            person (f.x - 13 * sc, f.y - 4 * sc, sc * 0.86f, false, body.darker (0.35f), false, false, false);
            person (f.x + 13 * sc, f.y - 4 * sc, sc * 0.86f, false, body.darker (0.35f), false, false, false);
            person (f.x, f.y, sc, false, body, false, false, false);
        }
        else if (kind == 1)
        {   // Mädchen: kleiner, mit Zöpfen und Teddybär im Arm
            const float cs = sc * 0.6f;
            person (f.x, f.y, cs, true, body, false, false, true);
            const float tx = f.x - 7 * cs, ty = f.y - 30 * cs + bob;
            const Colour fur (0xffb27a45), dark (0xff5a3a1e);
            g.setColour (fur);
            g.fillEllipse (tx - 8 * cs, ty - 6 * cs, 16 * cs, 17 * cs);                 // Bauch
            g.fillEllipse (tx - 13 * cs, ty - 3 * cs, 7 * cs, 6 * cs);                 // Arme
            g.fillEllipse (tx + 6 * cs, ty - 3 * cs, 7 * cs, 6 * cs);
            g.fillEllipse (tx - 8 * cs, ty + 8 * cs, 7 * cs, 6 * cs);                  // Füße
            g.fillEllipse (tx + 1 * cs, ty + 8 * cs, 7 * cs, 6 * cs);
            g.fillEllipse (tx - 7 * cs, ty - 19 * cs, 14 * cs, 14 * cs);               // Kopf
            g.fillEllipse (tx - 8.5f * cs, ty - 21 * cs, 6 * cs, 6 * cs);              // Ohren
            g.fillEllipse (tx + 2.5f * cs, ty - 21 * cs, 6 * cs, 6 * cs);
            g.setColour (fur.brighter (0.45f));
            g.fillEllipse (tx - 3.5f * cs, ty - 3 * cs, 7 * cs, 8 * cs);               // heller Bauchfleck
            g.fillEllipse (tx - 3.5f * cs, ty - 12 * cs, 7 * cs, 5 * cs);              // Schnauze
            g.setColour (dark);
            g.fillEllipse (tx - 3.6f * cs, ty - 15.5f * cs, 2.2f * cs, 2.2f * cs);     // Augen
            g.fillEllipse (tx + 1.4f * cs, ty - 15.5f * cs, 2.2f * cs, 2.2f * cs);
            g.fillEllipse (tx - 1.3f * cs, ty - 11.6f * cs, 2.6f * cs, 1.8f * cs);     // Nase
        }
        else if (kind == 4)
        {   // Kinderchor: drei Kinder – zwei Mädchen mit Zöpfen, ein Junge (die äußeren leicht dahinter)
            person (f.x - 15 * sc, f.y - 4 * sc, sc * 0.5f, true, body.darker (0.3f), false, false, true);
            person (f.x + 15 * sc, f.y - 4 * sc, sc * 0.5f, false, body.darker (0.3f), false, false, true);
            person (f.x, f.y, sc * 0.56f, true, body, false, false, true);
        }
        else if (kind == 5)
        {   // Junge: klein, Streifen-Shirt, Wuschelhaare, Fußball unterm Arm
            const float cs = sc * 0.6f;
            person (f.x, f.y, cs, false, body, false, false, true);
            const float bx = f.x - 15 * cs, by = f.y - 38 * cs + bob, br = 7.5f * cs;
            g.setColour (Colours::white.withAlpha (0.95f)); g.fillEllipse (bx - br, by - br, 2 * br, 2 * br);
            g.setColour (Colour (0xff2a2a30));
            Path pent; for (int k = 0; k < 5; ++k) { const float a = -MathConstants<float>::halfPi + k * MathConstants<float>::twoPi / 5.0f;
                                                     const Point<float> pt (bx + std::cos (a) * br * 0.38f, by + std::sin (a) * br * 0.38f);
                                                     if (k == 0) pent.startNewSubPath (pt); else pent.lineTo (pt); }
            pent.closeSubPath(); g.fillPath (pent);
            for (int k = 0; k < 5; ++k) { const float a = -MathConstants<float>::halfPi + (k + 0.5f) * MathConstants<float>::twoPi / 5.0f;
                                          g.fillEllipse (bx + std::cos (a) * br * 0.82f - 1.4f * cs, by + std::sin (a) * br * 0.82f - 1.4f * cs, 2.8f * cs, 2.8f * cs); }
            g.drawEllipse (bx - br, by - br, 2 * br, 2 * br, 0.8f);
        }
        else person (f.x, f.y, sc, fem, body, kind == 3, kind == 3, false);
        // Mikrofon
        g.setColour (Colour (0xff9aa0ad));
        const float micH = special == 2 ? 40.0f : (kind == 1 || kind == 5) ? 42.0f : kind == 4 ? 40.0f : 64.0f,
                    micX = special == 3 ? -16.0f : special == 1 ? 34.0f : special == 2 ? 34.0f : kind == 2 ? 26.0f : kind == 4 ? 24.0f : (kind == 1 || kind == 5) ? 13.0f : 16.0f;
        g.drawLine (f.x + micX * sc, f.y, f.x + micX * sc, f.y - micH * sc, 1.6f);
        g.fillEllipse (f.x + (micX - 5) * sc, f.y - (micH + 8) * sc, 10 * sc, 10 * sc);
        // Name
        g.setColour (i == selected ? Colours::white : c.brighter (0.2f)); g.setFont (font (10.0f));
        g.drawText (displayName (names[i]), Rectangle<float> (f.x - 50, f.y + 14 * sc, 100, 13), Justification::centred);
        const float pan = param (proc, pid::hPan (i));
        g.setColour (col::sDim); g.setFont (font (8.5f, false));
        g.drawText ((std::abs (pan) < 0.5f ? String ("C") : (pan < 0 ? "L" : "R") + String (roundToInt (std::abs (pan))))
                        + "  ·  " + String (roundToInt (param (proc, pid::hLvl (i)))) + " %",
                    Rectangle<float> (f.x - 50, f.y + 26 * sc, 100, 11), Justification::centred);
    }
    if (! any)
    {
        g.setColour (col::sDim); g.setFont (font (12.0f, false));
        bool anyVoice = false; for (auto& n : names) anyVoice = anyVoice || n.isNotEmpty();
        const String msg = anyVoice ? tr ("The stage is empty – click the name of a voice below.\nDrag: left/right = stereo image, front = louder, back = quieter.", "Die Bühne ist leer – unten auf den Namen einer Stimme klicken.\nZiehen: links/rechts = Stereobild, vorne = lauter, hinten = leiser.")
                                    : tr ("No voices found yet.\n", "Noch keine Stimmen gefunden.\n") + (hint.isNotEmpty() ? hint : String())
                                      + tr ("\n\nPut contentvec.onnx, female1.onnx, male1.onnx into the folder  Documents\\KieseMusic Stimmen\nor click  VOICES FOLDER  on the left.", "\n\nLege contentvec.onnx, female1.onnx, male1.onnx in den Ordner  Dokumente\\KieseMusic Stimmen\noder klicke links auf  STIMMEN-ORDNER.");
        g.drawFittedText (msg, getLocalBounds().reduced (60, 30), Justification::centred, 7);
        return;
    }
}

void HarmonyStage::mouseDown (const MouseEvent& e)
{
    dragging = hit (e.position);
    if (dragging >= 0)
    {
        selected = dragging;
        if (onSelect) onSelect (dragging);
        grabOffset = e.position - figurePos (dragging);
        for (auto id : { pid::hPan (dragging), pid::hLvl (dragging) }) if (auto* p = proc.apvts.getParameter (id)) p->beginChangeGesture();
    }
}
void HarmonyStage::mouseDrag (const MouseEvent& e)
{
    if (dragging < 0) return;
    const auto pos = e.position - grabOffset;
    const auto r = getLocalBounds().toFloat();
    // nach vorne/hinten = Lautstärke, links/rechts = Stereoposition
    const float back = depthY (0.0f), front = depthY (1.0f);
    const float depth = jlimit (0.0f, 1.0f, (pos.y - back) / (front - back));
    const float pan = jlimit (-1.0f, 1.0f, (pos.x - r.getCentreX()) / halfWidth (depth));
    if (auto* p = proc.apvts.getParameter (pid::hPan (dragging))) p->setValueNotifyingHost (p->convertTo0to1 (std::round (pan * 100.0f)));
    if (auto* p = proc.apvts.getParameter (pid::hLvl (dragging))) p->setValueNotifyingHost (p->convertTo0to1 (std::round (depth * 100.0f)));
    repaint();
}
void HarmonyStage::paintOverChildren (Graphics& g)
{
    if (! dropHover) return;
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    g.setColour (col::gold.withAlpha (0.12f)); g.fillRoundedRectangle (r, 14.0f);
    g.setColour (col::gold.withAlpha (0.9f)); g.drawRoundedRectangle (r, 14.0f, 2.5f);
    g.setFont (font (13.0f)); g.drawText (tr ("Drop the singer here", "Sänger hier auf die Bühne stellen"), r.removeFromTop (40.0f), Justification::centred);
}

bool HarmonyStage::isInterestedInDragSource (const SourceDetails& d) { return d.description.toString().startsWith ("kmvoice:"); }
void HarmonyStage::itemDropped (const SourceDetails& d)
{
    dropHover = false;
    const int slot = d.description.toString().fromFirstOccurrenceOf ("kmvoice:", false, false).getIntValue();
    if (! isPositiveAndBelow (slot, km::harmony::kVisible)) return;
    const auto pos = d.localPosition.toFloat() + Point<float> (0.0f, 30.0f);      // Fallpunkt ~ Füße der Figur
    const auto r = getLocalBounds().toFloat();
    const float back = depthY (0.0f), front = depthY (1.0f);
    const float depth = jlimit (0.05f, 1.0f, (pos.y - back) / (front - back));
    const float pan = jlimit (-1.0f, 1.0f, (pos.x - r.getCentreX()) / halfWidth (depth));
    setParamGesture (proc, pid::hPan (slot), std::round (pan * 100.0f));
    setParamGesture (proc, pid::hLvl (slot), std::round (depth * 100.0f));
    setParamGesture (proc, pid::hOn (slot), 1.0f);
    selected = slot;
    if (onSelect) onSelect (slot);
    repaint();
}

void HarmonyStage::mouseUp (const MouseEvent&)
{
    if (dragging >= 0)
        for (auto id : { pid::hPan (dragging), pid::hLvl (dragging) }) if (auto* p = proc.apvts.getParameter (id)) p->endChangeGesture();
    dragging = -1;
}
void HarmonyStage::mouseDoubleClick (const MouseEvent& e)
{
    const int h = hit (e.position);
    if (h >= 0) setParamGesture (proc, pid::hPan (h), 0.0f);
}

//------------------------------------------------------------------------------
VoiceTile::VoiceTile (KMVocalPushProcessor& p, int s)
    : slot (s), proc (p), level (p.apvts, pid::hLvl (s), tr ("LEVEL", "PEGEL")), octave (p.apvts, pid::hOct (s), choices::hOctave),
      interval (p.apvts, pid::hInt (s), kmlang::items (choices::hInterval)), midiNote (p.apvts, pid::hMidi (s), choices::hMidiNote),
      soloAtt (p.apvts, pid::hSolo (s), soloBtn)
{
    soloBtn.setClickingTogglesState (true);
    soloBtn.setTooltip (tr ("SOLO: hear only this voice (several at once possible)", "SOLO: nur diese Stimme(n) hören – mehrere gleichzeitig möglich"));
    addAndMakeVisible (soloBtn);
    addAndMakeVisible (level); addAndMakeVisible (octave); addAndMakeVisible (interval); addChildComponent (midiNote);
    midiNote.setTooltip (tr ("Which MIDI note this voice sings: NOTE 1 = lowest held note, NOTE 2 = second lowest … AUTO = distributed automatically", "Welche MIDI-Note diese Stimme singt: NOTE 1 = tiefste gehaltene Note, NOTE 2 = zweittiefste … AUTO = automatisch verteilt"));
    midiNote.setJustificationType (Justification::centred);
    octave.setTooltip (tr ("Octave of the voice (without sidechain and with MIDI)", "Oktave der Stimme (ohne Sidechain und bei MIDI)"));
    interval.setTooltip (tr ("Interval to the lead vocal (KEY and CHORD DETECTOR)", "Intervall zur Leadstimme (TONART und CHORD DETECTOR)"));
    interval.setJustificationType (Justification::centred);
}

void VoiceTile::setVoice (const String& n, int m, float lv, int nt, bool sel, float ad)
{
    araDone = ad;
    const bool changedName = n != name;
    name = n; mode = m; note = nt; selected = sel;
    if (changedName) setTooltip (n.isEmpty() ? String() : n.replaceCharacter ('_', ' '));   // voller Name beim Drüberfahren
    meter = jmax (jlimit (0.0f, 1.0f, lv * 4.0f), meter * 0.88f);
    const bool on = param (proc, pid::hOn (slot)) > 0.5f;
    const bool has = name.isNotEmpty();
    const bool scale = mode == km::harmony::modeBeat || mode == km::harmony::modeKey;
    soloBtn.setVisible (has); soloBtn.setAlpha (on ? 1.0f : 0.4f);
    level.setEnabled (has); octave.setEnabled (has && ! scale); interval.setEnabled (has); midiNote.setEnabled (has);
    const float a = ! has ? 0.25f : (on ? 1.0f : 0.5f);
    level.setAlpha (a);
    octave.setVisible (! scale); octave.setAlpha (a);
    interval.setVisible (scale); interval.setAlpha (a);
    midiNote.setVisible (mode == km::harmony::modeMidi); midiNote.setAlpha (a);
    // Sonderstimmen ohne Intervall: Pop Choir (folgt den Akkorden), Flüstern (unisono)
    const int sp = ! has ? 0 : slot == proc.choirSlot() ? 2 : proc.slotKind (slot) == km::harmony::vkWhisper ? 3 : 0;
    if (sp != special) { special = sp; }
    if (special != 0) { octave.setVisible (false); interval.setVisible (false); midiNote.setVisible (false); }
    if (changedName) resized();
    repaint();
}

void VoiceTile::paint (Graphics& g)
{
    const auto& t = th();
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const bool on = param (proc, pid::hOn (slot)) > 0.5f && name.isNotEmpty();
    const bool fem = proc.slotIsFemale (slot);
    const Colour c = voiceColour (slot); juce::ignoreUnused (fem);
    g.setColour (on ? c.withAlpha (0.12f) : t.well); g.fillRoundedRectangle (r, 10.0f);
    g.setColour (selected ? Colours::white.withAlpha (0.8f) : (on ? c : t.wellBorder)); g.drawRoundedRectangle (r, 10.0f, selected ? 1.6f : 1.0f);
    // Kopfzeile: LED + Name (klicken = an/aus)
    auto head = r.removeFromTop (26).reduced (8, 0).withTrimmedRight (23);
    auto led = head.removeFromLeft (12).withSizeKeepingCentre (11, 11);
    g.setColour (on ? c : t.dim.withAlpha (0.4f)); g.fillEllipse (led);
    if (on) { g.setColour (c.withAlpha (0.3f)); g.drawEllipse (led.expanded (2.0f), 1.5f); }
    head.removeFromLeft (4);
    g.setColour (name.isEmpty() ? t.dim.withAlpha (0.5f) : (on ? c.brighter (0.15f) : c.withAlpha (0.6f))); g.setFont (font (12.0f));
    g.drawFittedText (name.isEmpty() ? tr ("– empty –", "– frei –") : displayName (name), head.toNearestInt(), Justification::centredLeft, 1, 0.62f);
    // Pegelanzeige unten
    auto mr = getLocalBounds().toFloat().reduced (9.0f, 0).removeFromBottom (8).withTrimmedBottom (4);
    g.setColour (Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (mr, 2.0f);
    if (on) { g.setColour (c); g.fillRoundedRectangle (mr.withWidth (mr.getWidth() * meter), 2.0f); }
    if (on && araDone >= 0.0f)
    {   // ARA: Fortschritt der Hintergrundberechnung dieser Stimme
        const bool fin = araDone >= 0.999f;
        g.setColour (fin ? Colour (0xff7ee08a) : col::gold); g.setFont (font (10.0f));
        g.drawText (fin ? tr ("✓ done", "✓ fertig") : String (roundToInt (araDone * 100.0f)) + " %",
                    Rectangle<float> (r.getX(), mr.getY() - 13, r.getWidth() - 6, 11), Justification::centredLeft);
        if (! fin)
        {
            g.setColour (col::gold.withAlpha (0.35f)); g.fillRoundedRectangle (mr, 2.0f);
            g.setColour (col::gold); g.fillRoundedRectangle (mr.withWidth (mr.getWidth() * araDone), 2.0f);
        }
    }
    if (special >= 2 && name.isNotEmpty())
    {   // Hinweis statt Intervall
        g.setColour (on ? c.withAlpha (0.85f) : t.dim); g.setFont (font (9.0f, false));
        const String hint = special == 2 ? (proc.choirLoaded() ? tr ("follows the chords", "folgt den Akkorden") : tr ("loading …", "lädt …")) : tr ("unison · no pitch", "unisono · ohne Ton");
        g.drawText (hint, Rectangle<float> (r.getX() + 8, 28 + 36, r.getWidth() - 16, 22), Justification::centred);
    }
    if (on && note >= 0 && special == 0)
    {
        g.setColour (t.dim); g.setFont (font (8.5f, false));
        g.drawText (String (kNoteNames[note % 12]) + String (note / 12 - 1), Rectangle<float> (r.getX(), mr.getY() - 13, r.getWidth() - 6, 11), Justification::centredRight);
    }
}

void VoiceTile::resized()
{
    soloBtn.setBounds (getWidth() - 8 - 20, 5, 20, 18);
    auto r = getLocalBounds().reduced (12, 0);
    r.removeFromTop (28);
    level.setBounds (r.removeFromTop (30)); r.removeFromTop (6);
    // Oktave (OKTAVE/MIDI) bzw. Intervall (TONART/BEAT) in derselben Zeile; MIDI-Note darunter
    const auto row = r.removeFromTop (24);
    octave.setBounds (row); interval.setBounds (row);
    r.removeFromTop (6);
    midiNote.setBounds (r.removeFromTop (24));
}

void VoiceTile::mouseDrag (const MouseEvent& e)
{
    // Kachel auf die Bühne ziehen (Drag & Drop) – zusätzlich zum kleinen Knopf oben links
    if (name.isEmpty() || e.getDistanceFromDragStart() < 8) return;
    if (auto* c = DragAndDropContainer::findParentDragContainerFor (this))
        if (! c->isDragAndDropActive())
        {
            auto img = createComponentSnapshot (getLocalBounds(), true, 1.0f);
            img.multiplyAllAlphas (0.75f);
            c->startDragging ("kmvoice:" + String (slot), this, ScaledImage (img), true);
        }
}

void VoiceTile::mouseUp (const MouseEvent& e)
{
    if (e.mouseWasDraggedSinceMouseDown() && e.getDistanceFromDragStart() >= 8) return;   // war ein Drag & Drop
    if (name.isEmpty()) { if (onEmptyClick) onEmptyClick(); return; }
    // nur der kleine runde Knopf oben links schaltet die Stimme an/aus – Klick auf die Fläche wählt sie aus (Tastatur)
    const bool onLed = e.x < 30 && e.y < 28;
    if (onLed) setParamGesture (proc, pid::hOn (slot), param (proc, pid::hOn (slot)) > 0.5f ? 0.0f : 1.0f);
    if (onSelect) onSelect (slot);
}

//------------------------------------------------------------------------------
HarmonyPage::HarmonyPage (KMVocalPushProcessor& p)
    : proc (p), modeSel (p.apvts, pid::hMode, kmlang::items (choices::hModes)), master (p.apvts, pid::hMaster, tr ("HARMONY LEVEL", "HARMONIE-PEGEL")),
      feeling (p.apvts, pid::hFeeling, tr ("FEELING", "GEFÜHL")), humanize (p.apvts, pid::hHumanize, tr ("HUMANIZE", "MENSCHLICH")), reverbPlus (p.apvts, pid::hReverbPlus, tr ("REVERB+", "HALL+")), doubler (p.apvts, pid::hDoubler, tr ("DOUBLER", "VERDOPPLER")), compression (p.apvts, pid::hComp, tr ("COMP-\nRESSION", "KOM-\nPRESSION")), stage (p),
      leadMuteAtt (p.apvts, pid::hLeadMute, leadMuteBtn), noteKeys (p)
{
    modeSel.setTooltip (tr ("HARMONY MODE\nKEY: choose the key yourself\nCHORD DETECTOR: harmonies follow the chords of your song (recommended – see ?)\nMIDI: voices sing your MIDI notes", "HARMONIE-MODUS\nTONART: Tonart selbst wählen\nCHORD DETECTOR: Harmonien folgen den Akkorden deines Songs (empfohlen – siehe ?)\nMIDI: Stimmen singen deine MIDI-Noten"));
    helpBtn.setTooltip ("Quick guide: CHORD DETECTOR");
    helpBtn.onClick = [this] { showChordHelp(); };
    for (auto* c : std::initializer_list<Component*> { &helpBtn, &folderBtn, &modeSel, &master, &feeling, &humanize, &reverbPlus, &doubler, &compression, &modeScreen, &stage, &araStrip }) addAndMakeVisible (c);
    folderBtn.setButtonText (tr ("VOICES FOLDER", "STIMMEN-ORDNER"));
    speedSel.addItem (tr ("AI: GENTLE", "KI: SCHONEND"), 1);
    speedSel.addItem (tr ("AI: NORMAL", "KI: NORMAL"), 2);
    speedSel.addItem (tr ("AI: FAST", "KI: SCHNELL"), 3);
    speedSel.setSelectedId (proc.harmonySpeed() + 1, dontSendNotification);
    speedSel.onChange = [this] { proc.setHarmonySpeed (speedSel.getSelectedId() - 1); };
    speedSel.setTooltip (tr ("How many processor cores an AI voice may use (saved per computer). GENTLE: slower, but most stable – recommended if the plugin crashes while voices load. FAST: quickest.",
                             "Wie viele Prozessorkerne eine KI-Stimme benutzen darf (gilt für diesen Rechner). SCHONEND: langsamer, aber am stabilsten – empfohlen, falls das Plugin beim Laden der Stimmen abstürzt. SCHNELL: am schnellsten."));
    addAndMakeVisible (speedSel);
    folderBtn.onClick = [this] { chooseFolder(); };
    presetBtn.setButtonText (tr ("PRESETS", "VORLAGEN") + String::fromUTF8 ("  ▾"));
    presetBtn.setTooltip (tr ("HARMONY presets: voices, levels, positions, intervals and the 5 faders in one click", "HARMONIE-Vorlagen: Stimmen, Pegel, Positionen, Intervalle und die 5 Fader mit einem Klick"));
    presetBtn.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetBtn);
    master.setTooltip (tr ("Overall level of all harmony voices", "Gesamtlautstärke aller Harmonie-Stimmen"));
    feeling.setTooltip (tr ("FEELING: how soft and soulful the harmonies sing – left precise, right very soulful.", "GEFÜHL: wie weich und gefühlvoll die Harmonien singen – links präzise, rechts sehr gefühlvoll."));
    doubler.setTooltip (tr ("DOUBLER: makes the choir denser and wider (harmonies only).", "VERDOPPLER: macht den Chor dichter und breiter (nur auf den Harmonien)."));
    compression.setTooltip (tr ("COMPRESSION: every harmony voice gets its own compressor – your level balance stays, each voice is compressed the same. Low = human and in the background, high = poppy and upfront.",
                                "KOMPRESSION: jede Harmonie-Stimme hat ihren eigenen Kompressor – dein Lautstärke-Verhältnis bleibt, jede Stimme wird gleich komprimiert. Wenig = menschlich im Hintergrund, viel = poppig und vorne."));
    reverbPlus.setTooltip (tr ("REVERB+: big extra reverb on the choir only (not on the lead) – blend it in here.", "HALL+: großer Extra-Hall nur auf den Chor (nicht auf die Hauptstimme) – hier einblenden."));
    humanize.setTooltip (tr ("HUMANIZE: makes the choir humanly imperfect – 0 = exact. Works instantly.", "MENSCHLICH: macht den Chor menschlich unperfekt – 0 = exakt. Wirkt sofort."));
    for (int i = 0; i < km::harmony::kVisible; ++i)
    {
        auto* t = tiles.add (new VoiceTile (p, i));
        t->onSelect = [this] (int s) { select (s); };
        t->onEmptyClick = [this] { chooseFolder(); };
        addAndMakeVisible (t);
    }
    stage.onSelect = [this] (int s) { select (s); };
    leadMuteBtn.setButtonText (tr ("MUTE LEAD", "LEADSTIMME STUMM"));
    leadMuteBtn.setClickingTogglesState (true);
    leadMuteBtn.setTooltip (tr ("Mute the lead vocal – you only hear the choir (with reverb/delay)", "Hauptstimme stummschalten – man hört nur noch den Chor (mit Hall/Delay)"));
    addAndMakeVisible (leadMuteBtn);
    clearBtn.setButtonText (tr ("CLEAR ALL", "ALLE RUNTER"));
    clearBtn.setTooltip (tr ("Take all singers off the stage (switch all voices off)", "Alle Sänger von der Bühne nehmen (alle Stimmen aus)"));
    clearBtn.onClick = [this] { for (int i = 0; i < km::harmony::kVisible; ++i) { setParamGesture (proc, pid::hOn (i), 0.0f); setParamGesture (proc, pid::hSolo (i), 0.0f); } };
    addAndMakeVisible (clearBtn);
    for (int i = 0; i < 7; ++i)
    {
        auto* b = keyBtns.add (new TextButton (choices::hKeyNotes[i]));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { setParamGesture (proc, pid::hKeyNote, (float) i); resetMasksToKey(); };
        b->setTooltip (tr ("Root note of the key", "Grundton der Tonart"));
        addChildComponent (b);
    }
    sharpBtn.onClick = [this] { setParamGesture (proc, pid::hKeyAcc, param (proc, pid::hKeyAcc) == 1.0f ? 0.0f : 1.0f); resetMasksToKey(); };
    flatBtn.onClick  = [this] { setParamGesture (proc, pid::hKeyAcc, param (proc, pid::hKeyAcc) == 2.0f ? 0.0f : 2.0f); resetMasksToKey(); };
    majBtn.onClick   = [this] { setParamGesture (proc, pid::hKeyMinor, 0.0f); resetMasksToKey(); };
    minBtn.onClick   = [this] { setParamGesture (proc, pid::hKeyMinor, 1.0f); resetMasksToKey(); };
    addChildComponent (noteKeys);
    sharpBtn.setTooltip (tr ("Sharp (#): root one semitone up – click again = off", "Kreuz (#): Grundton einen Halbton höher – nochmal klicken = aus"));
    flatBtn.setTooltip (tr ("Flat (b): root one semitone down – click again = off", "b: Grundton einen Halbton tiefer – nochmal klicken = aus"));
    for (auto* b : { &sharpBtn, &flatBtn, &majBtn, &minBtn }) addChildComponent (b);
    stage.setTooltip (tr ("Drag singers: left/right = stereo image, front = louder, back = quieter · double-click = center", "Sänger ziehen: links/rechts = Stereobild, nach vorne = lauter, nach hinten = leiser · Doppelklick = Mitte"));
    modeScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        auto line = [&] (const String& a, const String& b, Colour cb = col::sText)
        {
            auto row = r.removeFromTop (17);
            screenText (g, row, a, Justification::centredLeft, 9.5f);
            g.setColour (cb); g.setFont (font (11.0f)); g.drawText (b, row, Justification::centredRight);
        };
        if (mode == km::harmony::modeKey) r.removeFromTop (74 + 82);      // Platz für Tonart-Knöpfe und Tastatur
        const String modes[4] = { tr ("OCTAVE", "OKTAVE"), "CHORD DETECTOR", "MIDI", tr ("KEY", "TONART") };
        line (tr ("MODE", "MODUS"), modes[jlimit (0, 3, mode)], col::gold);
        const Colour okC (0xff7ee08a), badC (0xffff6a50);
        if (mode == km::harmony::modeBeat)
        {
            const bool sig = scDb > -60.0f;
            if (detectorOk) line ("CHORD DETECTOR", tr ("connected ✓", "verbunden ✓"), okC);
            else line ("SIDECHAIN", sig ? String::fromUTF8 ("Signal ✓  ") + String (roundToInt (scDb)) + " dB" : String (tr ("no signal – see ?", "kein Signal – siehe ?")), sig ? okC : badC);
            static const char* minorNames[12] = { "c", "cis", "d", "es", "e", "f", "fis", "g", "gis", "a", "b", "h" };
            const int maj = keyMinor ? (keyTonic + 3) % 12 : keyTonic, mnr = (maj + 9) % 12;
            line (tr ("KEY", "TONART"), keyKnown ? (kmlang::de() ? String (kNoteNames[maj]) + "-Dur / " + minorNames[mnr] + "-Moll"
                                                             : String (kNoteNames[maj]) + " major / " + kNoteNames[mnr] + " minor") : tr ("detecting …", "wird erkannt …"));
            line (tr ("CHORD", "AKKORD"), chordRoot >= 0 ? String (kNoteNames[chordRoot]) + (chordMinor ? "m" : "") : String ("-"));
        }
        else if (mode == km::harmony::modeMidi)
        {
            line (tr ("MIDI INPUT", "MIDI-EINGANG"), midiHeld > 0 ? String (midiHeld) + (midiHeld == 1 ? tr (" note", " Note") : tr (" notes", " Noten")) + String::fromUTF8 (" ✓") : String (tr ("no notes", "keine Noten")), midiHeld > 0 ? okC : col::sDim);
            line (tr ("CHORD", "AKKORD"), chordRoot >= 0 ? String (kNoteNames[chordRoot]) + (chordMinor ? "m" : "") : String ("-"));
        }
        else if (mode == km::harmony::modeKey)
        {
            static const char* majN[12] = { "C", "C#/Db", "D", "D#/Eb", "E", "F", "F#/Gb", "G", "G#/Ab", "A", "A#/Bb", "B" };
            const String acc = keyAcc == 1 ? "#" : (keyAcc == 2 ? "b" : "");
            line (tr ("KEY", "TONART"), choices::hKeyNotes[keyNote] + acc + (keyMinorSel ? " MINOR" : " MAJOR") + "  (" + majN[KMVocalPushProcessor::keyTonic (keyNote, keyAcc)] + ")");
        }
        else line (tr ("OCTAVE", "OKTAVE"), tr ("per voice below", "pro Stimme unten"));
        line (tr ("VOICES", "STIMMEN"), loading ? tr ("loading …", "lädt …") : String (loaded) + tr (" loaded", " geladen"), loading ? col::gold : col::sText);
        auto bar = r.removeFromTop (17);
        screenText (g, bar, tr ("LOAD", "AUSLASTUNG"), Justification::centredLeft, 9.5f);
        g.setColour (cpu > 0.95f ? Colour (0xffff6a50) : col::sText); g.setFont (font (10.0f));
        g.drawText (loaded > 0 ? String (roundToInt (cpu * 100.0f)) + " %" : String ("-"), bar, Justification::centredRight);
        drawBar (g, bar.withTrimmedLeft (78).withTrimmedRight (44).withSizeKeepingCentre (bar.getWidth() - 122, 6), jlimit (0.0f, 1.0f, cpu));
        r.removeFromTop (4);
        if (loading)
        {
            g.setColour (col::gold); g.setFont (font (9.5f, false));
            g.drawFittedText (tr ("Loading AI voices – the first time takes 10–30 seconds …", "KI-Stimmen werden geladen – das dauert beim ersten Mal 10–30 Sekunden …"), r.toNearestInt(), Justification::topLeft, 4, 0.85f);
        }
        else if (errText.isNotEmpty() || overload)
        {
            g.setColour (Colour (0xffff6a50)); g.setFont (font (9.0f, false));
            g.drawFittedText (errText.isNotEmpty() ? errText : tr ("Computer can't keep up – activate fewer voices", "Rechner kommt nicht hinterher – weniger Stimmen aktivieren"), r.toNearestInt(), Justification::topLeft, 8, 0.8f);
        }
        else
        {
            g.setColour (col::sDim); g.setFont (font (9.0f, false));
            const String help = mode == km::harmony::modeBeat ? tr ("Chords come from the \"Chord Detector\" (ARA) or via sidechain. Pick 3rd/5th per voice below. Guide: ?", "Akkorde kommen vom \"Chord Detector\" (ARA) oder per Sidechain. Pro Stimme unten Terz/Quinte wählen. Anleitung: ?")
                              : mode == km::harmony::modeMidi ? tr ("Send a MIDI track to the plugin. Choose per voice below which note it sings (NOTE 1 = lowest).", "MIDI-Spur an das Plugin schicken. Pro Stimme unten wählen, welche Note sie singt (NOTE 1 = tiefste).")
                              : mode == km::harmony::modeKey ? tr ("Choose the key above. Per voice below 3rd/5th/octave – matching the key.", "Tonart oben wählen. Pro Stimme unten Terz/Quinte/Oktave – passend zur Tonart.")
                              : tr ("Every voice sings the lead – choose the octave per voice below.", "Jede Stimme singt die Lead – pro Stimme unten die Oktave wählen.");
            g.drawFittedText (help, r.toNearestInt(), Justification::topLeft, 5, 0.85f);
        }
    };
}

void HarmonyPage::select (int s)
{
    stage.selected = s;
    stage.repaint();
}

void HarmonyPage::resetMasksToKey()
{
    // neue Tonart: alle Stimmen dürfen genau die Töne der Tonart singen
    const int m = KMVocalPushProcessor::scaleMask (KMVocalPushProcessor::keyTonic ((int) param (proc, pid::hKeyNote), (int) param (proc, pid::hKeyAcc)), param (proc, pid::hKeyMinor) > 0.5f);
    for (int i = 0; i < km::harmony::kVisible; ++i) setParamGesture (proc, pid::hMask (i), (float) m);
}

void HarmonyPage::chooseFolder()
{
    auto start = proc.getHarmonyFolder();
    if (! start.isDirectory()) start = KMVocalPushProcessor::defaultHarmonyFolder();
    if (! start.isDirectory()) start = File::getSpecialLocation (File::userDocumentsDirectory);
    chooser = std::make_unique<FileChooser> (tr ("Choose the folder with the voices (contentvec.onnx + female1.onnx …)", "Ordner mit den Stimmen (contentvec.onnx + female1.onnx …) wählen"), start);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (dir.isDirectory())
        {
            proc.setHarmonyFolder (dir); slowTick = 0; cache.invalidate(); repaint();
            if (proc.harmonySlotNames().joinIntoString ("").isEmpty())
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, tr ("HARMONY", "HARMONIE"),
                    tr ("No voices were found in this folder.\n\nThe folder must contain  contentvec.onnx  and e.g.  female1.onnx / male1.onnx  (the .onnx extension matters).", "In diesem Ordner wurden keine Stimmen gefunden.\n\nDer Ordner muss die Dateien  contentvec.onnx  und z. B.  female1.onnx / male1.onnx  enthalten (die Endung .onnx ist wichtig)."));
        }
    });
}

void HarmonyPage::renderStatic (Graphics& g)
{
    const auto& t = th();
    drawBackground (g, getLocalBounds().toFloat());
    drawHeader (g, kmLogo(), getWidth(), getHeight());
    drawSectionLabel (g, Rectangle<float> (0, 70, (float) getWidth(), 16), tr ("HARMONY ENGINE  ·  AI VOICES", "HARMONIE-ENGINE  ·  KI-STIMMEN"));
    drawGlassCard (g, leftCard.toFloat(), "01", "", 18.0f);
    drawGlassCard (g, stageCard.toFloat(), "02", "", 18.0f);
    drawGlassCard (g, tilesCard.toFloat(), "03", "", 18.0f);
    g.setColour (t.text); g.setFont (font (11.0f));
    g.drawText (tr ("VOICES & CONTROL", "STIMMEN & STEUERUNG"), leftCard.getX() + 44, leftCard.getY() + 12, leftCard.getWidth() - 60, 18, Justification::centredLeft);
    g.drawText (tr ("STAGE  ·  STEREO IMAGE", "BÜHNE  ·  STEREOBILD"), stageCard.getX() + 44, stageCard.getY() + 12, 300, 18, Justification::centredLeft);
    g.setColour (t.text); g.setFont (font (11.0f));
    g.drawText (tr ("VOICES", "STIMMEN"), tilesCard.getX() + 44, tilesCard.getY() + 12, 300, 18, Justification::centredLeft);
    {   // Trennlinie: links die normalen Stimmen, rechts die Sonderstimmen
        const auto a = tilesCard.reduced (12).withTrimmedTop (34);
        ColourGradient cg (col::gold.withAlpha (0.0f), (float) specialSepX, (float) a.getY() - 4, col::gold.withAlpha (0.0f), (float) specialSepX, (float) a.getBottom() + 4, false);
        cg.addColour (0.5, col::gold.withAlpha (0.55f));
        g.setGradientFill (cg); g.fillRect ((float) specialSepX, (float) a.getY() - 4, 1.5f, (float) a.getHeight() + 8);
        g.setColour (col::gold.withAlpha (0.85f)); g.setFont (font (10.0f));
        g.drawText (String::fromUTF8 ("★  ") + tr ("SPECIAL VOICES", "SONDERSTIMMEN"), specialArea, Justification::centredLeft);
    }
    g.setFont (font (9.0f, false));
    g.drawFittedText (folderText, Rectangle<int> (leftCard.getX() + 14, folderBtn.getBottom() + 4, leftCard.getWidth() - 28 - 144, 26), Justification::centredLeft, 2, 0.8f);
    g.setColour (t.dim); g.setFont (font (9.0f));
    g.drawText (tr ("HARMONY MODE", "HARMONIE-MODUS"), leftCard.getX() + 14, modeSel.getY() - 15, 200, 12, Justification::centredLeft);
    {   // unter "CHORD DETECTOR": Empfehlung
        const int w3 = modeSel.getWidth() / 3;
        g.setColour (col::gold); g.setFont (font (10.5f));
        g.drawText (tr ("RECOMMENDED", "EMPFOHLEN"), modeSel.getX() + w3 - 20, modeSel.getBottom() + 3, w3 + 40, 15, Justification::centred);
    }
}

void HarmonyPage::showChordHelp()
{
    const String txt = String::fromUTF8 (
        "Let the harmonies follow the chords of your song automatically.\n\n"
        "1.  Put \"Chord Detector\" on a track that plays the chords (piano, guitar, pad – or a simple chord guide track without drums). In Reaper insert it as an ARA effect.\n\n"
        "2.  Wait until it shows \"Ready\" and the chord timeline. If a chord is wrong, click it and pick the right one.\n\n"
        "3.  On your lead vocal, load Vocal Mix Designer via ARA, switch HARMONY on and choose CHORD DETECTOR.\n\n"
        "4.  Turn on voices and pick an interval for each (3rd / 5th above or below). Every chord change is followed automatically – the harmonies are rendered in the background.\n\n"
        "Tip: Without ARA you can send the chord track to the plugin's sidechain input instead (needs much more CPU).");
    AlertWindow::showAsync (MessageBoxOptions().withIconType (MessageBoxIconType::InfoIcon).withTitle ("CHORD DETECTOR  -  Quick Guide")
                                .withMessage (txt).withButton ("OK").withAssociatedComponent (this), nullptr);
}

void HarmonyPage::paint (Graphics& g) { cache.draw (g, *this, [this] (Graphics& ig) { renderStatic (ig); }); }

void HarmonyPage::resized()
{
    cache.invalidate();
    const int top = 96, bottom = getHeight() - 30;
    leftCard = { 16, top, 300, bottom - top };
    stageCard = { 326, top, getWidth() - 326 - 16, 318 };
    tilesCard = { 326, stageCard.getBottom() + 10, stageCard.getWidth(), bottom - stageCard.getBottom() - 10 };
    folderBtn.setBounds (leftCard.getX() + 14, leftCard.getY() + 38, leftCard.getWidth() - 28 - 124, 28);
    presetBtn.setBounds (folderBtn.getRight() + 8, folderBtn.getY(), 116, 28);
    speedSel.setBounds (leftCard.getRight() - 14 - 136, folderBtn.getBottom() + 6, 136, 22);
    modeSel.setBounds (leftCard.getX() + 14, folderBtn.getBottom() + 50, leftCard.getWidth() - 28, 26);
    // Info-Box (mit den Tonart-Knöpfen) oben, Fader unten
    helpBtn.setBounds (leftCard.getRight() - 14 - 20, modeSel.getY() - 22, 20, 20);
    // bei TONART brauchen die Tasten den Platz – sonst ist der Info-Kasten kompakter und die Fader werden länger
    laidOutMode = (int) param (proc, pid::hMode);
    const bool keyMode = laidOutMode == 0;
    modeScreen.setBounds (leftCard.getX() + 12, modeSel.getBottom() + 20, leftCard.getWidth() - 24, keyMode ? 282 : 176);
    {
        auto in = modeScreen.getBounds().reduced (10, 0).withTrimmedTop (10);
        auto row1 = in.removeFromTop (28);
        const int bw = (row1.getWidth() - 6 * 4) / 7;
        for (int i = 0; i < keyBtns.size(); ++i) keyBtns[i]->setBounds (row1.getX() + i * (bw + 4), row1.getY(), bw, 28);
        in.removeFromTop (6);
        auto row2 = in.removeFromTop (26);
        // #, b, MAJOR, MINOR: alle gleich breit (heben sich von den Grundton-Knöpfen ab)
        const int qw = (row2.getWidth() - 3 * 4 - 8) / 4;
        sharpBtn.setBounds (row2.removeFromLeft (qw)); row2.removeFromLeft (4);
        flatBtn.setBounds (row2.removeFromLeft (qw)); row2.removeFromLeft (12);
        majBtn.setBounds (row2.removeFromLeft (qw)); row2.removeFromLeft (4);
        minBtn.setBounds (row2);
        in.removeFromTop (6);
        noteKeys.setBounds (in.removeFromTop (78));
    }
    auto fr = Rectangle<int> (leftCard.getX() + 10, modeScreen.getBottom() + 12, leftCard.getWidth() - 20, leftCard.getBottom() - modeScreen.getBottom() - 22);
    const int fw = fr.getWidth() / 6;
    for (auto* f : { &master, &compression, &feeling, &humanize, &reverbPlus }) f->setBounds (fr.removeFromLeft (fw));
    doubler.setBounds (fr);
    {
        auto sa = stageCard.reduced (12).withTrimmedTop (26);
        araStrip.setBounds (sa.removeFromBottom (54));
        leadMuteBtn.setBounds (stageCard.getRight() - 12 - 150, stageCard.getY() + 8, 150, 22);
        clearBtn.setBounds (leadMuteBtn.getX() - 8 - 110, stageCard.getY() + 8, 110, 22);
        sa.removeFromBottom (6);
        stage.setBounds (sa);
    }
    // Kacheln: 2 Reihen à 6 Stimmen
    auto area = tilesCard.reduced (12).withTrimmedTop (34);
    const int cols = km::harmony::kVisible / 2, rowGap = 10;
    const int rowH = (area.getHeight() - rowGap) / 2;
    // rechts die 2 Sonderstimmen pro Reihe, mit etwas Abstand und Trennlinie
    const int sepGap = 22;
    const int tw = (area.getWidth() - sepGap) / cols;
    for (int i = 0; i < km::harmony::kVisible; ++i)
    {
        const int c = i % cols;
        tiles[i]->setBounds (area.getX() + c * tw + (c >= cols - 4 ? sepGap : 0), area.getY() + (i / cols) * (rowH + rowGap), tw - 6, rowH);
    }
    specialSepX = area.getX() + (cols - 4) * tw + sepGap / 2 - 3;
    specialArea = { specialSepX + sepGap / 2, tilesCard.getY() + 12, area.getRight() - specialSepX - sepGap / 2, 18 };
}

void HarmonyPage::tick (float phase)
{
    if ((int) param (proc, pid::hMode) != laidOutMode) resized();
    auto& st = proc.harmony.status;
    if (slowTick-- <= 0)
    {
        slowTick = 15;
        if (isVisible() && ++rescanCount % 4 == 0) proc.rescanHarmony();    // neue Dateien/Ordner werden ohne Neustart erkannt
        names = proc.harmonySlotNames();
        const auto dir = proc.getHarmonyFolder();
        const String ft = dir.isDirectory() ? dir.getFullPathName() : tr ("No folder yet – please choose one", "Noch kein Ordner – bitte wählen");
        if (ft != folderText) { folderText = ft; cache.invalidate(); repaint(); }
        errText = proc.harmonyError();
        backend = loading ? tr ("loading …", "lädt …") : kmort::backendInfo();
        if (loaded > 0 && ++logCount % 20 == 0)
            proc.harmonyLog ("Auslastung " + String (roundToInt (cpu * 100.0f)) + " % mit " + String (loaded) + " Stimme(n), " + backend
                             + ", Stueck " + String (roundToInt (proc.harmony.status.chunkMs.load())) + " ms");
    }
    if (! isVisible()) return;
    mode = st.mode.load(); keyTonic = st.keyTonic.load(); keyMinor = st.keyMinor.load();
    chordRoot = st.chordRoot.load(); chordMinor = st.chordMinor.load(); loaded = st.loadedVoices.load();
    midiHeld = st.midiHeld.load(); scDb = st.scDb.load(); keyKnown = st.keyKnown.load(); detectorOk = proc.chordDetectorLinked();
    mode = KMVocalPushProcessor::engineMode ((int) param (proc, pid::hMode));   // Anzeige folgt sofort der Auswahl
    keyNote = (int) param (proc, pid::hKeyNote); keyAcc = (int) param (proc, pid::hKeyAcc); keyMinorSel = param (proc, pid::hKeyMinor) > 0.5f;
    {
        const bool km_ = mode == km::harmony::modeKey;
        for (int i = 0; i < keyBtns.size(); ++i) { keyBtns[i]->setVisible (km_); keyBtns[i]->setToggleState (i == keyNote, dontSendNotification); }
        for (auto* b : { &sharpBtn, &flatBtn, &majBtn, &minBtn }) b->setVisible (km_);
        noteKeys.setVisible (km_);
        if (km_)
        {
            int sel = stage.selected;
            if (sel < 0 || sel >= names.size() || sel >= km::harmony::kVisible || names[sel].isEmpty())
                for (int i = 0; i < names.size() && i < km::harmony::kVisible; ++i) if (names[i].isNotEmpty() && param (proc, pid::hOn (i)) > 0.5f) { sel = i; break; }
            if (sel >= km::harmony::kVisible) sel = -1;
            if (sel != stage.selected && sel >= 0) select (sel);
            noteKeys.update (sel, sel >= 0 && sel < names.size() ? names[sel] : String(), sel >= 0 && proc.slotIsFemale (sel),
                             KMVocalPushProcessor::keyTonic (keyNote, keyAcc), keyMinorSel, sel >= 0 ? proc.currentNote (sel) : -1);
        }
        sharpBtn.setToggleState (keyAcc == 1, dontSendNotification); flatBtn.setToggleState (keyAcc == 2, dontSendNotification);
        majBtn.setToggleState (! keyMinorSel, dontSendNotification); minBtn.setToggleState (keyMinorSel, dontSendNotification);
    }
    overload = st.overload.load(); loading = st.loading.load(); active = proc.harmony.isActive();
    if (active) errText = proc.harmonyError();
    cpu = cpu * 0.8f + st.cpu.load() * 0.2f;
    modeScreen.repaint();
    stage.update (names, phase);
    araSt = proc.getAraStatus();
    araStrip.roles = proc.araRoles();
    araStrip.update (araSt, active, roundToInt (proc.harmony.latencySamples() * 1000.0 / juce::jmax (1.0, proc.getSampleRate())), phase);
    for (auto* t : tiles)
        t->setVoice (t->slot < names.size() ? names[t->slot] : String(), mode, st.level[(size_t) t->slot].load(),
                     active && loaded > 0 ? st.note[(size_t) t->slot].load() : -1, stage.selected == t->slot,
                     araSt.bound ? araSt.slotDone[(size_t) t->slot] : -1.0f);
}

//------------------------------------------------------------------------------
void AraStrip::paint (Graphics& g)
{
    const String rolesText = roles;
    auto r = getLocalBounds().toFloat();
    g.setColour (col::screen); g.fillRoundedRectangle (r, 10.0f);
    g.setColour (Colours::white.withAlpha (0.06f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    auto in = r.reduced (12.0f, 7.0f);
    auto row1 = in.removeFromTop (18.0f);
    const Colour green (0xff7ee08a), red (0xffff6a50);
    // Modus-Plakette
    const bool bound = st.bound;
    const String badge = bound ? tr ("ARA · IN BACKGROUND", "ARA · IM HINTERGRUND") : tr ("REAL-TIME", "ECHTZEIT");
    const Colour bc = bound ? green : col::orange;
    auto b = row1.removeFromLeft (bound ? 150.0f : 90.0f);
    g.setColour (bc.withAlpha (0.18f)); g.fillRoundedRectangle (b, 9.0f);
    g.setColour (bc); g.drawRoundedRectangle (b.reduced (0.5f), 9.0f, 1.0f);
    g.setFont (font (9.5f)); g.drawText (badge, b, Justification::centred);
    row1.removeFromLeft (10.0f);

    String activity, detail;
    Colour ac = col::sText;
    float overall = -1.0f;
    if (bound)
    {
        activity = st.activity; detail = st.detail;
        using P = kmara::Status;
        if (st.phase == P::computing || st.phase == P::readingAudio || st.phase == P::loadingModels) ac = col::gold;
        else if (st.phase == P::ready) ac = green;
        else if (st.phase == P::error) ac = red;
        if (st.phase != P::noVoices && st.phase != P::noAudio && st.phase != P::notAvailable) overall = st.overall;
    }
    else
    {
        activity = live ? tr ("Processing live  ·  latency approx. ", "Rechnet live mit  ·  Verzögerung ca. ") + String (latMs) + tr (" ms (compensated by the DAW)", " ms (gleicht die DAW aus)")
                        : tr ("Ready – processes live as soon as a voice is switched on", "Bereit – rechnet live, sobald eine Stimme eingeschaltet ist");
        auto& d = kmara::diag();
        detail = tr ("ARA diagnosis:  built into plugin ", "ARA-Diagnose:  im Plugin eingebaut ") + (kmara::compiledWithAra() ? String::fromUTF8 ("✓") : String (tr ("NO", "NEIN")))
               + tr ("  ·  host requested ARA: ", "  ·  Host hat ARA angefragt: ") + (d.factory.load() > 0 ? tr ("yes", "ja") : tr ("no", "nein"))
               + tr ("  ·  documents: ", "  ·  Dokumente: ") + String (d.documents.load()) + tr ("  ·  bindings: ", "  ·  Bindungen: ") + String (d.binds.load())
               + String::fromUTF8 ("  ·  Renderer: ") + String (d.renderers.load()) + tr ("  ·  this instance: ", "  ·  diese Instanz: ") + rolesText
               + tr ("   →  Reaper: Preferences › Plug-ins › enable ARA, rescan the plugin and insert it again.", "   →  Reaper: Preferences › Plug-ins › ARA einschalten, Plugin neu scannen und neu einfügen.");
    }
    // Aktivität (bei laufender Arbeit mit kleinem drehenden Punkt)
    if (bound && (st.phase == kmara::Status::computing || st.phase == kmara::Status::readingAudio || st.phase == kmara::Status::loadingModels))
    {
        auto d = row1.removeFromLeft (14.0f).withSizeKeepingCentre (10.0f, 10.0f);
        const float a = ph * 0.25f;
        g.setColour (col::gold.withAlpha (0.25f)); g.drawEllipse (d, 2.0f);
        Path arc; arc.addCentredArc (d.getCentreX(), d.getCentreY(), 5.0f, 5.0f, a, 0.0f, 1.6f, true);
        g.setColour (col::gold); g.strokePath (arc, PathStrokeType (2.0f));
        row1.removeFromLeft (6.0f);
    }
    if (overall >= 0.0f)
    {
        auto pr = row1.removeFromRight (60.0f);
        g.setColour (overall >= 0.999f ? green : col::gold); g.setFont (font (14.0f));
        g.drawText (String (roundToInt (overall * 100.0f)) + " %", pr, Justification::centredRight);
    }
    g.setColour (ac); g.setFont (font (12.0f));
    g.drawFittedText (activity, row1.toNearestInt(), Justification::centredLeft, 1, 0.8f);

    in.removeFromTop (2.0f);
    auto row2 = in.removeFromTop (13.0f);
    g.setColour (col::sDim); g.setFont (font (9.5f, false));
    g.drawFittedText (detail, row2.toNearestInt(), Justification::centredLeft, 1, 0.75f);

    // Zeitleiste: jede Aufnahme auf der Spur; gold = fertig berechnet, gestreift = wird gerade berechnet
    in.removeFromTop (3.0f);
    auto bar = in.removeFromTop (8.0f);
    if (bound && ! st.regions.empty() && st.songEnd > st.songStart)
    {
        const double span = st.songEnd - st.songStart;
        auto xOf = [&] (double t) { return bar.getX() + (float) ((t - st.songStart) / span) * bar.getWidth(); };
        g.setColour (Colours::white.withAlpha (0.04f)); g.fillRoundedRectangle (bar, 3.0f);
        for (auto& rg : st.regions)
        {
            Rectangle<float> rr (xOf (rg.start), bar.getY(), jmax (2.0f, xOf (rg.end) - xOf (rg.start)), bar.getHeight());
            g.setColour (Colours::white.withAlpha (0.13f)); g.fillRoundedRectangle (rr, 2.0f);
            if (rg.audioState == 2)
            {
                g.setColour (rg.done >= 0.999f ? green.withAlpha (0.85f) : col::gold);
                g.fillRoundedRectangle (rr.withWidth (rr.getWidth() * rg.done), 2.0f);
            }
            if (rg.working || rg.audioState == 1)
            {
                Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (rr.toNearestInt());
                g.setColour (Colours::white.withAlpha (0.18f));
                const float off = std::fmod (ph * 1.5f, 12.0f);
                for (float x = rr.getX() - 12.0f + off; x < rr.getRight(); x += 12.0f)
                {
                    Path p; p.startNewSubPath (x, rr.getBottom()); p.lineTo (x + 6.0f, rr.getY()); p.lineTo (x + 10.0f, rr.getY()); p.lineTo (x + 4.0f, rr.getBottom()); p.closeSubPath();
                    g.fillPath (p);
                }
            }
        }
        if (st.playhead >= st.songStart && st.playhead <= st.songEnd)
        {
            g.setColour (Colours::white);
            g.fillRect (Rectangle<float> (xOf (st.playhead) - 1.0f, bar.getY() - 2.0f, 2.0f, bar.getHeight() + 4.0f));
        }
    }
}

//------------------------------------------------------------------------------
NoteKeys::NoteKeys (KMVocalPushProcessor& p) : proc (p)
{
    allBtn.setTooltip (tr ("Apply this note selection to all voices", "Diese Tonauswahl auf alle Stimmen übertragen"));
    allBtn.onClick = [this]
    {
        if (slot < 0) return;
        for (int i = 0; i < km::harmony::kVisible; ++i) setParamGesture (proc, pid::hMask (i), (float) mask);
    };
    addAndMakeVisible (allBtn);
    setTooltip (tr ("Click a key: hear the note and allow or block it for the selected voice. Red strike-through = not sung.", "Klick auf eine Taste: Ton hören und für die ausgewählte Stimme erlauben oder sperren. Rot durchgestrichen = wird nicht gesungen."));
}

void NoteKeys::resized() { allBtn.setBounds (getWidth() - 74, 0, 74, 18); layoutKeys(); }
juce::Rectangle<float> NoteKeys::keyArea() const { return getLocalBounds().toFloat().withTrimmedTop (22.0f); }

void NoteKeys::layoutKeys()
{
    keys.clear();
    auto isBlack = [] (int m) { const int pc = m % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; };
    const int root = 60 + tonic;
    int first = root; if (isBlack (first)) --first;
    int last = root + 12; if (isBlack (last)) ++last;
    int whites = 0; for (int m = first; m <= last; ++m) if (! isBlack (m)) ++whites;
    const auto a = keyArea();
    const float ww = a.getWidth() / (float) juce::jmax (1, whites);
    int wi = 0;
    for (int m = first; m <= last; ++m)
        if (! isBlack (m)) { keys.push_back ({ m, Rectangle<float> (a.getX() + wi * ww, a.getY(), ww, a.getHeight()), false }); ++wi; }
    wi = 0;
    for (int m = first; m <= last; ++m)
    {
        if (! isBlack (m)) { ++wi; continue; }
        const float x = a.getX() + wi * ww;
        keys.push_back ({ m, Rectangle<float> (x - ww * 0.32f, a.getY(), ww * 0.64f, a.getHeight() * 0.6f), true });
    }
}

void NoteKeys::update (int s, const String& nm, bool fem, int t, bool mi, int sing)
{
    // ohne ausgewählte Stimme neutral anzeigen (alle Töne der Tonart frei, keine X)
    const int m = s >= 0 ? (int) param (proc, pid::hMask (s)) : KMVocalPushProcessor::scaleMask (t, mi);
    const bool relayout = t != tonic;
    if (s == slot && nm == name && t == tonic && mi == minor && sing == singing && m == mask) return;
    slot = s; name = nm; female = fem; tonic = t; minor = mi; singing = sing; mask = m;
    scale = KMVocalPushProcessor::scaleMask (tonic, minor);
    if (relayout || keys.empty()) layoutKeys();
    allBtn.setEnabled (slot >= 0);
    repaint();
}

void NoteKeys::paint (Graphics& g)
{
    static const char* nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const Colour vc = female ? col::gold : col::orange;
    g.setFont (font (9.5f));
    g.setColour (col::sDim);
    g.drawText (tr ("NOTES FOR: ", "TÖNE FÜR: "), 0, 0, 70, 18, Justification::centredLeft);
    g.setColour (slot >= 0 ? vc : col::sDim);
    g.drawText (slot >= 0 ? (name.isNotEmpty() ? name.toUpperCase() : String ("-")) : tr ("(click a voice below)", "(Stimme unten anklicken)"), 62, 0, getWidth() - 140, 18, Justification::centredLeft);
    const int singPc = singing >= 0 ? singing % 12 : -1;
    auto drawKey = [&] (const Key& k)
    {
        const int pc = k.midi % 12;
        const bool on = ((mask >> pc) & 1) != 0;
        const bool inScale = ((scale >> pc) & 1) != 0;
        auto r = k.r.reduced (k.black ? 0.5f : 1.0f, 0.0f);
        Colour base = k.black ? Colour (0xff1c1e24) : Colour (0xffe9e6df);
        if (! on) base = k.black ? Colour (0xff2a2a2e) : Colour (0xff6b6b70);
        g.setColour (base); g.fillRoundedRectangle (r, 3.0f);
        if (pc == singPc && on)
        {   // gerade gesungen
            g.setColour (vc.withAlpha (0.85f)); g.fillRoundedRectangle (r.reduced (2.0f), 3.0f);
        }
        g.setColour (Colours::black.withAlpha (0.6f)); g.drawRoundedRectangle (r, 3.0f, 1.0f);
        if (on && ! inScale) { g.setColour (col::gold); g.drawRoundedRectangle (r.reduced (1.5f), 3.0f, 1.5f); }   // zusätzlich erlaubt
        if (! on)
        {   // gesperrt: rotes X
            auto x = r.withSizeKeepingCentre (jmin (r.getWidth(), 14.0f), jmin (r.getWidth(), 14.0f)).withY (k.black ? r.getY() + 6.0f : r.getBottom() - 30.0f);
            g.setColour (Colour (0xffff4d3a));
            g.drawLine (x.getX(), x.getY(), x.getRight(), x.getBottom(), 2.2f);
            g.drawLine (x.getRight(), x.getY(), x.getX(), x.getBottom(), 2.2f);
        }
        if (! k.black)
        {
            g.setColour (on ? Colour (0xff333333) : Colour (0xff3a3a3a)); g.setFont (font (8.5f));
            g.drawText (nn[pc], r.withTrimmedTop (r.getHeight() - 13.0f), Justification::centred);
        }
    };
    for (auto& k : keys) if (! k.black) drawKey (k);
    for (auto& k : keys) if (k.black) drawKey (k);
}

void NoteKeys::mouseDown (const MouseEvent& e)
{
    // Ton hören, solange die Taste gedrückt ist (Männerstimmen eine Oktave tiefer)
    const Key* hit = nullptr;
    for (auto& k : keys) if (k.black && k.r.contains (e.position)) hit = &k;
    if (hit == nullptr) for (auto& k : keys) if (! k.black && k.r.contains (e.position)) hit = &k;
    if (hit != nullptr) proc.previewNote = hit->midi - (slot >= 0 && ! female ? 12 : 0);
}

void NoteKeys::mouseUp (const MouseEvent& e)
{
    proc.previewNote = -1;
    if (slot < 0) return;
    if (e.mouseWasDraggedSinceMouseDown() && e.getDistanceFromDragStart() > 6) return;
    const Key* hit = nullptr;
    for (auto& k : keys) if (k.black && k.r.contains (e.position)) hit = &k;
    if (hit == nullptr) for (auto& k : keys) if (! k.black && k.r.contains (e.position)) hit = &k;
    if (hit == nullptr) return;
    const int pc = hit->midi % 12;
    const int m = mask ^ (1 << pc);
    if ((m & 0xFFF) == 0) return;     // mindestens ein Ton bleibt erlaubt
    setParamGesture (proc, pid::hMask (slot), (float) m);
}


//==============================================================================
// HARMONIC FX
//==============================================================================
static const String* hxEqIds() { static const String a[6] = { pid::hxEqLoF, pid::hxEqLoG, pid::hxEqMiF, pid::hxEqMiG, pid::hxEqHiF, pid::hxEqHiG }; return a; }
static const char* kHxNotes[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static String hxNoteName (int m) { return m < 0 ? String ("-") : String (kHxNotes[m % 12]) + String (m / 12 - 1); }
static const Colour kHxVoiceCol[6] = { Colour (0xffffc24a), Colour (0xffff8a3d), Colour (0xffb59ad8), Colour (0xff6fd0c4), Colour (0xffff7fa6), Colour (0xff8fb8ff) };

HarmonicFxPage::HarmonicFxPage (KMVocalPushProcessor& p)
    : proc (p), dlyPower (p.apvts, pid::hxDlyExt), revPower (p.apvts, pid::hxRevExt),
      dlyMode (p.apvts, pid::hxDlyMode, kmlang::items (choices::hxModes)), dlyOct (p.apvts, pid::hxDlyOct, kmlang::items (choices::hxOcts)),
      revType (p.apvts, pid::hxRevType, kmlang::items (choices::hxRevTypes)),
      revVoicing (p.apvts, pid::hxRevVoicing, kmlang::items (choices::hxVoicings)),
      dlyOrbit (p.apvts, pid::hxDlyOrbit, tr ("ORBIT", "KREISEN")), revOrbit (p.apvts, pid::hxRevOrbit, tr ("ORBIT", "KREISEN")),
      dlyFilter (p.apvts, pid::hxDlyHp, pid::hxDlyLp), revEq (p.apvts, hxEqIds()),
      dlyMix (p.apvts, pid::hxDlyMix, tr ("MIX", "ANTEIL")), dlyFb (p.apvts, pid::hxDlyFb, tr ("FEEDBACK", "RÜCKKOPPLUNG")), dlyDuck (p.apvts, pid::hxDlyDuck, tr ("DUCKING", "ABSENKUNG")),
      dlyOrbitRate (p.apvts, pid::hxDlyOrbitRate, tr ("ORBIT SPEED", "KREIS-TEMPO")),
      revMix (p.apvts, pid::hxRevMix, tr ("MIX", "ANTEIL")), revSize (p.apvts, pid::hxRevSize, tr ("SIZE", "GRÖSSE")), revGlide (p.apvts, pid::hxRevGlideDiv, tr ("GLIDE", "GLEITEN")),
      revDuck (p.apvts, pid::hxRevDuck, tr ("DUCKING", "ABSENKUNG")), revOrbitRate (p.apvts, pid::hxRevOrbitRate, tr ("ORBIT SPEED", "KREIS-TEMPO")),
      revVocal (p.apvts, pid::hxRevVocal, tr ("VOCAL", "STIMME")), revSynth (p.apvts, pid::hxRevSynth, tr ("SYNTH", "SYNTH")),
      fxMuteAtt (p.apvts, pid::hxMuteLead, fxMuteBtn)
{
    for (auto* c : std::initializer_list<Component*> { &chordScreen, &dlyScreen, &revScreen, &dlyPower, &revPower, &dlyMode, &dlyOct, &revType, &revVoicing,
                                                       &dlyOrbit, &revOrbit, &dlyFilter, &revEq, &dlyMix, &dlyFb, &dlyDuck, &dlyOrbitRate, &revMix, &revSize, &revGlide, &revDuck, &revOrbitRate, &revVocal, &revSynth })
        addAndMakeVisible (c);
    // Notenwert + Stimme sitzen direkt in den L/R-Lanes (über dem Bildschirm)
    auto combo = [&] (ComboBox& c, const StringArray& items, const String& id, std::unique_ptr<ComboBoxParameterAttachment>& att)
    {
        c.addItemList (items, 1); c.setJustificationType (Justification::centred);
        att = std::make_unique<ComboBoxParameterAttachment> (*p.apvts.getParameter (id), c);
        addAndMakeVisible (c);
    };
    combo (dlyDivL, choices::hxDivs, pid::hxDlyDivL, attDivL); combo (dlyDivR, choices::hxDivs, pid::hxDlyDivR, attDivR);
    combo (dlyRoleL, kmlang::items (choices::hxRoles), pid::hxDlyRoleL, attRoleL); combo (dlyRoleR, kmlang::items (choices::hxRoles), pid::hxDlyRoleR, attRoleR);
    chordScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r) { drawChords (g, r); };
    dlyScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r) { drawDelay (g, r); };
    revScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r) { drawReverb (g, r); };

    dlyPower.setTooltip (tr ("HARMONIC DELAY on/off – replaces the normal delay of the vocal chain", "HARMONIE-ECHO an/aus – ersetzt das normale Echo der Gesangskette"));
    revPower.setTooltip (tr ("CHORD REVERB on/off – replaces the normal reverb of the vocal chain", "AKKORD-HALL an/aus – ersetzt den normalen Hall der Gesangskette"));
    dlyMode.setTooltip (tr ("RANDOM: every repeat picks a new chord note  ·  FIXED: each side always sings its chosen voice", "ZUFALL: jede Wiederholung wählt neu  ·  FEST: jede Seite singt immer ihre gewählte Stimme"));
    dlyOct.setTooltip (tr ("RANDOM: spread the notes over 1 or 2 octaves", "ZUFALL: Töne über 1 oder 2 Oktaven verteilen"));
    dlyOrbit.setTooltip (tr ("ORBIT: the repeats circle around your head (best on headphones)", "KREISEN: die Wiederholungen kreisen hörbar um den Kopf (am besten mit Kopfhörer)"));
    revOrbit.setTooltip (tr ("ORBIT: the reverb voices slowly circle around the lead", "KREISEN: die Hall-Stimmen kreisen langsam um die Hauptstimme"));
    revVoicing.setTooltip (tr ("TRIAD: the reverb sings the chord  ·  BIG CHORD: 6 voices over about 2 octaves, like a choir", "DREIKLANG: der Hall singt den Akkord  ·  GROSSER AKKORD: 6 Stimmen über rund 2 Oktaven, wie ein Chor"));
    revVocal.setTooltip (tr ("Volume of the reverb made from your own voice", "Lautstärke des Halls aus deiner eigenen Stimme"));
    revSynth.setTooltip (tr ("Volume of the smooth, gliding synth layer – it takes its colour from your voice and fades like a reverb", "Lautstärke der weichen, gleitenden Synth-Fläche – sie nimmt die Klangfarbe deiner Stimme an und klingt aus wie ein Hall"));
    revGlide.setTooltip (tr ("How long the reverb voices glide into the next chord, in note values of the song tempo (they always arrive in time)", "Wie lange die Hall-Stimmen in den nächsten Akkord gleiten, als Notenwert im Song-Tempo (sie kommen immer rechtzeitig an)"));
    dlyFb.setTooltip (tr ("Number of repeats", "Wie viele Wiederholungen"));
    for (auto* c : { &dlyDivL, &dlyDivR }) c->setTooltip (tr ("Note value of the repeats", "Notenwert der Wiederholungen"));
    for (auto* c : { &dlyRoleL, &dlyRoleR }) c->setTooltip (tr ("Which harmony this side sings (FIXED mode)", "Welche Harmonie diese Seite singt (Modus FEST)"));
    dlyFilter.setTooltip (tr ("Low cut / high cut of the harmonic delay (double-click = default)", "Hochpass / Tiefpass des Harmonie-Echos (Doppelklick = Standard)"));
    revGlide.valueText = [] (double v) { return kmlang::item (choices::hxGlideDivs[jlimit (0, 5, roundToInt (v))]); };
    fxMuteBtn.setButtonText (tr ("MUTE LEAD", "LEADSTIMME STUMM"));
    fxMuteBtn.setClickingTogglesState (true);
    fxMuteBtn.setTooltip (tr ("Mute everything else – you only hear the HARMONIC FX (echo + chord reverb)", "Alles andere stumm – man hört nur die HARMONIE-FX (Echo + Akkord-Hall)"));
    addAndMakeVisible (fxMuteBtn);
    revType.setTooltip (tr ("CATHEDRAL: big, long hall  ·  VELVET PLATE: full, soft and airy  ·  PAD: a synth pad shaped by your singing",
                            "KATHEDRALE: großer, langer Hall  ·  SAMT-PLATTE: voll, weich und luftig  ·  FLÄCHE: eine Synthie-Fläche, geformt von deinem Gesang"));
}

void HarmonicFxPage::resized()
{
    cache.invalidate();
    const int top = 96, bottom = getHeight() - 30;
    chordCard = { 16, top, getWidth() - 32, 92 };
    const int cw = (getWidth() - 32 - 16) / 2;
    dlyCard = { 16, chordCard.getBottom() + 10, cw, bottom - chordCard.getBottom() - 10 };
    revCard = { dlyCard.getRight() + 16, dlyCard.getY(), cw, dlyCard.getHeight() };
    chordScreen.setBounds (chordCard.reduced (12).withTrimmedTop (24));
    fxMuteBtn.setBounds (chordCard.getRight() - 12 - 150, chordCard.getY() + 6, 150, 20);
    dlyPower.setBounds (dlyCard.getRight() - 44, dlyCard.getY() + 10, 28, 28);
    revPower.setBounds (revCard.getRight() - 44, revCard.getY() + 10, 28, 28);
    const int screenH = 300;
    {   // DELAY
        auto in = dlyCard.reduced (14).withTrimmedTop (34);
        dlyScreen.setBounds (in.removeFromTop (screenH));
        // Lanes (wie in drawDelay) – Notenwert/Stimme oben in jeder Lane, Hoch-/Tiefpass als Schieber links/rechts in der Grafik
        auto r = dlyScreen.getBounds().toFloat().reduced (8, 6);
        r.removeFromRight (r.getHeight() * 0.62f + 10); r.removeFromRight (8);
        laneL = r.removeFromTop (r.getHeight() * 0.5f - 3); r.removeFromTop (6); laneR = r;
        auto place = [] (Rectangle<float> lane, ComboBox& div, ComboBox& role)
        {
            const int y = (int) lane.getY() + 5, x = (int) lane.getX() + 30;
            div.setBounds (x, y, 74, 22); role.setBounds (x + 80, y, 104, 22);
        };
        place (laneL, dlyDivL, dlyRoleL); place (laneR, dlyDivR, dlyRoleR);
        dlyFilter.setBounds (laneL.getUnion (laneR).withTrimmedLeft (22).expanded (8, 6).toNearestInt());
        in.removeFromTop (34);
        auto row = in.removeFromTop (28);
        dlyMode.setBounds (row.removeFromLeft (200)); row.removeFromLeft (16); dlyOct.setBounds (row.removeFromLeft (230)); row.removeFromLeft (16);
        dlyOrbit.setBounds (row.removeFromLeft (110));
        in.removeFromTop (30);
        row = in.removeFromTop (34); const int ms = (row.getWidth() - 3 * 18) / 4;
        for (auto* s : { &dlyMix, &dlyFb, &dlyDuck, &dlyOrbitRate }) { s->setBounds (row.removeFromLeft (ms)); row.removeFromLeft (18); }
    }
    {   // REVERB
        auto in = revCard.reduced (14).withTrimmedTop (34);
        revScreen.setBounds (in.removeFromTop (screenH));
        auto plot = revScreen.getBounds().toFloat().reduced (8, 6); plot.removeFromRight (158);
        revEq.setBounds (plot.withTrimmedLeft (22).expanded (8, 6).toNearestInt());
        in.removeFromTop (34);
        auto row = in.removeFromTop (28);
        revType.setBounds (row.removeFromLeft (296)); row.removeFromLeft (14); revVoicing.setBounds (row.removeFromLeft (226)); row.removeFromLeft (16);
        revOrbit.setBounds (row.removeFromLeft (110));
        in.removeFromTop (30);
        row = in.removeFromTop (34); const int ms = (row.getWidth() - 6 * 10) / 7;
        for (auto* s : { &revVocal, &revSynth, &revMix, &revSize, &revGlide, &revDuck, &revOrbitRate }) { s->setBounds (row.removeFromLeft (ms)); row.removeFromLeft (10); }
    }
}

void HarmonicFxPage::renderStatic (Graphics& g)
{
    const auto& t = th();
    drawBackground (g, getLocalBounds().toFloat());          // fehlte: Seite war ohne Hintergrund, Logo und Fußzeile
    drawHeader (g, kmLogo(), getWidth(), getHeight());
    drawGlassCard (g, chordCard.toFloat(), "", tr ("CHORDS", "AKKORDE"));
    drawGlassCard (g, dlyCard.toFloat(), "01", tr ("HARMONIC DELAY", "HARMONIE-ECHO"));
    drawGlassCard (g, revCard.toFloat(), "02", tr ("CHORD REVERB", "AKKORD-HALL"));
    g.setColour (t.dim); g.setFont (font (9.0f));
    auto label = [&] (Component& c, const String& s) { g.drawText (s, c.getX(), c.getY() - 14, c.getWidth() + 80, 12, Justification::centredLeft); };
    label (dlyMode, tr ("MODE", "MODUS")); label (dlyOct, tr ("RANGE (RANDOM)", "BEREICH (ZUFALL)"));
    label (revType, tr ("REVERB TYPE", "HALL-TYP")); label (revVoicing, tr ("VOICES", "STIMMEN")); label (dlyOrbit, ""); label (revOrbit, "");
    g.setColour (t.dim); g.setFont (font (9.0f, false));
    g.drawText (tr ("replaces the normal delay", "ersetzt das normale Echo"), dlyCard.getRight() - 250, dlyCard.getY() + 16, 200, 14, Justification::centredRight);
    g.drawText (tr ("replaces the normal reverb", "ersetzt den normalen Hall"), revCard.getRight() - 250, revCard.getY() + 16, 200, 14, Justification::centredRight);
}

void HarmonicFxPage::paint (Graphics& g) { cache.draw (g, *this, [this] (Graphics& ig) { renderStatic (ig); }); }

void HarmonicFxPage::tick (float phase)
{
    ph = phase;
    if (! isVisible()) return;
    m = proc.harmonicFxMeters();
    tl = proc.chordTimeline();
    histPos = (histPos + 1) % kHist;
    for (int j = 0; j < km::hfx::kMaxRevVoices; ++j)
    {
        revHist[(size_t) j][(size_t) histPos] = j < m.revVoices && m.rLevel[(size_t) j] > 1e-4f ? m.rNote[(size_t) j] : -1.0f;
        revLvlHist[(size_t) j][(size_t) histPos] = j < m.revVoices ? m.rLevel[(size_t) j] : 0.0f;
    }
    leadHist[(size_t) histPos] = m.leadNote;
    if (m.leadNote > 0) leadRef += 0.03f * (m.leadNote - leadRef);
    const bool master = param (proc, pid::hfxOn) > 0.5f;
    const bool dOn = master && param (proc, pid::hxDlyExt) > 0.5f, rOn = master && param (proc, pid::hxRevExt) > 0.5f;
    auto dim = [] (std::initializer_list<Component*> cs, bool on) { for (auto* c : cs) { const float a = on ? 1.0f : 0.55f; if (std::abs (c->getAlpha() - a) > 0.01f) c->setAlpha (a); } };
    dim ({ &dlyScreen, &dlyDivL, &dlyDivR, &dlyRoleL, &dlyRoleR, &dlyMode, &dlyOct, &dlyOrbit, &dlyFilter, &dlyMix, &dlyFb, &dlyDuck, &dlyOrbitRate }, dOn);
    dim ({ &revScreen, &revType, &revVoicing, &revOrbit, &revEq, &revMix, &revSize, &revGlide, &revDuck, &revOrbitRate, &revVocal, &revSynth }, rOn);
    const bool fixed = (int) param (proc, pid::hxDlyMode) == 1;
    dlyRoleL.setEnabled (fixed); dlyRoleR.setEnabled (fixed); dlyOct.setEnabled (! fixed);
    dlyOrbitRate.setEnabled (param (proc, pid::hxDlyOrbit) > 0.5f); revOrbitRate.setEnabled (param (proc, pid::hxRevOrbit) > 0.5f);
    chordScreen.repaint(); dlyScreen.repaint(); revScreen.repaint(); dlyFilter.repaint(); revEq.repaint();
}

// Akkord-Zeitleiste: woher die Akkorde kommen, aktueller und nächster Akkord
void HarmonicFxPage::drawChords (Graphics& g, Rectangle<float> r)
{
    auto info = r.removeFromLeft (230);
    const bool ara = tl != nullptr && ! tl->empty();
    screenText (g, info.removeFromTop (14), ara ? tr ("SOURCE: CHORD DETECTOR (ARA) ✓", "QUELLE: CHORD DETECTOR (ARA) ✓") : m.live ? tr ("SOURCE: SIDECHAIN (LIVE)", "QUELLE: SIDECHAIN (LIVE)") : tr ("SOURCE: KEY (HARMONY)", "QUELLE: TONART (HARMONIE)"),
                Justification::centredLeft, 9.0f, ara ? Colour (0xff7ee08a) : col::sDim);
    g.setColour (col::gold); g.setFont (font (26.0f));
    g.drawText (kmchord::chordName (m.chord), info.removeFromLeft (100), Justification::centredLeft);
    if (m.nextChord >= 0 && m.nextChange > m.songTime)
    {
        g.setColour (col::sDim); g.setFont (font (11.0f, false));
        g.drawText (String::fromUTF8 ("→ ") + kmchord::chordName (m.nextChord) + "  in " + String (m.nextChange - m.songTime, 1) + " s", info, Justification::centredLeft);
    }
    r.removeFromLeft (10);
    const double t0 = m.songTime - 6.0, t1 = m.songTime + 10.0;
    auto xOf = [&] (double tt) { return r.getX() + (float) ((tt - t0) / (t1 - t0)) * r.getWidth(); };
    g.setColour (col::screen2); g.fillRoundedRectangle (r, 4.0f);
    if (ara)
        for (auto& s : tl->segs)
        {
            if (s.end < t0 || s.start > t1) continue;
            const float x0 = jmax (r.getX(), xOf (s.start)), x1 = jmin (r.getRight(), xOf (s.end));
            const Colour c = s.chord < 0 ? Colour (0xff3a3d45) : Colour::fromHSV ((float) ((s.chord / 2) % 12) / 12.0f, 0.35f, (s.chord & 1) ? 0.5f : 0.7f, 1.0f);
            g.setColour (c.withAlpha (0.85f)); g.fillRect (Rectangle<float> (x0 + 0.5f, r.getY() + 4, jmax (1.0f, x1 - x0 - 1.0f), r.getHeight() - 8));
            if (x1 - x0 > 22) { g.setColour (Colours::black.withAlpha (0.8f)); g.setFont (font (11.0f)); g.drawText (kmchord::chordName (s.chord), Rectangle<float> (x0, r.getY(), x1 - x0, r.getHeight()), Justification::centred); }
        }
    else
    {
        g.setColour (col::sDim); g.setFont (font (10.0f, false));
        g.drawText (tr ("For the whole chord progression: put \"Chord Detector\" (ARA) on the chord track – otherwise sidechain or the key from HARMONY",
                        "Für die ganze Akkordfolge: \"Chord Detector\" (ARA) auf die Akkord-Spur legen – sonst Sidechain oder Tonart aus HARMONIE"),
                    r.reduced (8, 0), Justification::centred);
    }
    g.setColour (Colours::white); g.fillRect (xOf (m.songTime) - 1.0f, r.getY(), 2.0f, r.getHeight());
}

// Delay: L/R-Lanes – jede Wiederholung als Tropfen auf der Höhe ihres Tons (höher = höher), rechts der Kreis um den Kopf
void HarmonicFxPage::drawDelay (Graphics& g, Rectangle<float> r)
{
    const bool orbit = param (proc, pid::hxDlyOrbit) > 0.5f;
    auto circ = r.removeFromRight (r.getHeight() * 0.62f + 10).reduced (4);
    r.removeFromRight (8);
    const double bpm = jmax (40.0, (double) proc.meters.bpm);
    const double TL = km::hfx::divBeats ((int) param (proc, pid::hxDlyDivL)) * 60.0 / bpm, TR = km::hfx::divBeats ((int) param (proc, pid::hxDlyDivR)) * 60.0 / bpm;
    const double tMax = jmax (TL, TR) * (km::hfx::kMaxRepeats + 0.5);
    const Colour cL = col::gold, cR = col::orange;
    const float ref = leadRef;
    auto lane = [&] (Rectangle<float> rr, int side, double T, Colour c)
    {
        g.setColour (col::screen2); g.fillRoundedRectangle (rr, 4.0f);
        screenText (g, rr.withWidth (24).reduced (6, 6), side == 0 ? "L" : "R", Justification::topLeft, 12.0f, c);
        // Tonhöhen-Bereich: Hauptstimme in der Mitte, ±1 Oktave (bei 2 Oktaven ±2)
        auto plot = rr.withTrimmedTop (32).withTrimmedBottom (6);
        const float span = (int) param (proc, pid::hxDlyOct) == 1 && (int) param (proc, pid::hxDlyMode) == 0 ? 25.0f : 14.0f;
        auto yOf = [&] (float note) { return jlimit (plot.getY() + 4, plot.getBottom() - 4, plot.getCentreY() - (note - ref) / span * plot.getHeight() * 0.5f); };
        const float x0 = rr.getX() + 30, w = rr.getWidth() - 40;
        // Hilfslinien: Hauptstimme, ±1 Oktave
        g.setColour (Colours::white.withAlpha (0.18f)); g.drawLine (x0, plot.getCentreY(), rr.getRight() - 6, plot.getCentreY(), 1.0f);
        for (float o : { -12.0f, 12.0f })
        {
            const float yy = yOf (ref + o);
            g.setColour (col::sDim.withAlpha (0.18f));
            for (float x = x0; x < rr.getRight() - 6; x += 6) g.fillRect (x, yy, 3.0f, 1.0f);
        }
        screenText (g, Rectangle<float> (rr.getX() + 4, yOf (ref + 12) - 6, 28, 10), "+12", Justification::centredLeft, 7.5f, col::sDim);
        screenText (g, Rectangle<float> (rr.getX() + 4, yOf (ref - 12) - 4, 28, 10), "-12", Justification::centredLeft, 7.5f, col::sDim);
        // Halbton-Raster (fein)
        for (int st = -(int) span; st <= (int) span; ++st)
        {
            if (st % 12 == 0) continue;
            g.setColour (Colours::white.withAlpha (0.03f)); g.fillRect (x0, std::round (yOf (ref + (float) st)), rr.getRight() - 6 - x0, 1.0f);
        }
        // Zeit jeder Wiederholung (ms) oben an der Spur
        for (int k = 0; k < km::hfx::kMaxRepeats; ++k)
        {
            const float x = x0 + (float) ((k + 1) * T / tMax) * w;
            if (x > rr.getRight() - 8) break;
            g.setColour (Colours::white.withAlpha (0.12f)); g.fillRect (x - 0.5f, rr.getBottom() - 5, 1.0f, 3.0f);
            if (k < 2) screenText (g, Rectangle<float> (x - 22, rr.getBottom() - 15, 44, 10), String (roundToInt ((k + 1) * T * 1000.0)) + " ms", Justification::centred, 7.0f, col::sDim);
        }
        // Hauptstimme (jetzt)
        const float ly = m.leadNote > 0 ? yOf (m.leadNote) : plot.getCentreY();
        g.setColour (Colours::white); g.fillEllipse (x0 - 5, ly - 5, 10, 10);
        // Wiederholungen
        float px = x0, py = ly;
        for (int k = 0; k < km::hfx::kMaxRepeats; ++k)
        {
            const int i = side * km::hfx::kMaxRepeats + k;
            const float lvl = jlimit (0.0f, 1.0f, m.dLevel[(size_t) i] * 40.0f);
            const float x = x0 + (float) ((k + 1) * T / tMax) * w;
            if (x > rr.getRight() - 8) break;
            const bool has = m.dNote[(size_t) i] >= 0;
            const float y = has ? yOf ((float) m.dNote[(size_t) i]) : plot.getCentreY();
            if (lvl > 0.03f && has) { g.setColour (c.withAlpha (0.12f + 0.3f * lvl)); g.drawLine (px, py, x, y, 1.0f); }
            const float rad = 3.0f + 7.0f * lvl;
            // Tropfen-Form
            Path drop; drop.startNewSubPath (x, y - rad * 1.6f);
            drop.cubicTo (x + rad * 0.9f, y - rad * 0.4f, x + rad, y + rad * 0.9f, x, y + rad);
            drop.cubicTo (x - rad, y + rad * 0.9f, x - rad * 0.9f, y - rad * 0.4f, x, y - rad * 1.6f);
            g.setColour (c.withAlpha (0.15f + 0.85f * lvl)); g.fillPath (drop);
            if (lvl > 0.05f && has)
            {
                g.setColour (col::sText.withAlpha (0.4f + 0.6f * lvl)); g.setFont (font (8.5f));
                g.drawText (hxNoteName (m.dNote[(size_t) i]), Rectangle<float> (x - 20, y + rad + 1, 40, 10), Justification::centred);
                screenText (g, Rectangle<float> (x - 20, y + rad + 10, 40, 9), String (roundToInt (Decibels::gainToDecibels (m.dLevel[(size_t) i], -60.0f))) + " dB", Justification::centred, 6.5f, col::sDim);
            }
            px = x; py = y;
        }
    };
    auto top = r.removeFromTop (r.getHeight() * 0.5f - 3); r.removeFromTop (6);
    lane (top, 0, TL, cL); lane (r, 1, TR, cR);
    // Kreis (Draufsicht): Kopf in der Mitte, Nase = vorne
    const auto c = circ.getCentre(); const float R = jmin (circ.getWidth(), circ.getHeight()) * 0.42f;
    g.setColour (col::sDim.withAlpha (0.35f)); g.drawEllipse (c.x - R, c.y - R, 2 * R, 2 * R, 1.0f);
    g.setColour (col::sDim.withAlpha (0.8f)); g.setFont (font (8.5f, false));
    g.drawText (tr ("FRONT", "VORNE"), Rectangle<float> (c.x - 30, c.y - R - 13, 60, 10), Justification::centred);
    g.drawText (tr ("BACK", "HINTEN"), Rectangle<float> (c.x - 30, c.y + R + 3, 60, 10), Justification::centred);
    g.setColour (col::sText); g.fillEllipse (c.x - 9, c.y - 9, 18, 18);
    Path nose; nose.addTriangle (c.x - 4, c.y - 8, c.x + 4, c.y - 8, c.x, c.y - 14); g.fillPath (nose);
    g.fillEllipse (c.x - 11, c.y - 3, 3, 6); g.fillEllipse (c.x + 8, c.y - 3, 3, 6);
    for (int i = 0; i < 2 * km::hfx::kMaxRepeats; ++i)
    {
        const float lvl = jlimit (0.0f, 1.0f, m.dLevel[(size_t) i] * 40.0f);
        if (lvl < 0.03f) continue;
        const int k = i % km::hfx::kMaxRepeats;
        const float ang = orbit ? m.dAngle[(size_t) i] : (i < km::hfx::kMaxRepeats ? -1.2f : 1.2f);
        const float rr = R * (orbit ? 0.92f : (0.55f + 0.08f * k));
        const float x = c.x + std::sin (ang) * rr, y = c.y - std::cos (ang) * rr;
        const float rad = 3.0f + 6.0f * lvl;
        g.setColour ((i < km::hfx::kMaxRepeats ? cL : cR).withAlpha (0.2f + 0.8f * lvl));
        g.fillEllipse (x - rad, y - rad, 2 * rad, 2 * rad);
    }
    if (! orbit) { g.setColour (col::sDim); g.setFont (font (8.5f, false)); g.drawText (tr ("ORBIT OFF", "KREISEN AUS"), Rectangle<float> (c.x - 40, c.y + 16, 80, 10), Justification::centred); }
}

// Hall: Linien der Hall-Stimmen über die Zeit (gleiten sichtbar in den neuen Akkord), Hauptstimme als Punkte
void HarmonicFxPage::drawReverb (Graphics& g, Rectangle<float> r)
{
    const bool orbit = param (proc, pid::hxRevOrbit) > 0.5f;
    auto side = r.removeFromRight (150); r.removeFromRight (8);
    g.setColour (col::screen2); g.fillRoundedRectangle (r, 4.0f);
    float lo = 200, hi = -200;
    for (auto& h : revHist) for (float v : h) if (v > 0) { lo = jmin (lo, v); hi = jmax (hi, v); }
    for (float v : leadHist) if (v > 0) { lo = jmin (lo, v); hi = jmax (hi, v); }
    if (lo > hi) { lo = 52; hi = 72; }
    lo -= 3; hi += 3; if (hi - lo < 14) { const float mid = 0.5f * (lo + hi); lo = mid - 7; hi = mid + 7; }
    auto axis = r.removeFromBottom (12.0f);
    auto yOf = [&] (float note) { return r.getBottom() - 6 - (note - lo) / (hi - lo) * (r.getHeight() - 12); };
    // Halbton-Raster: jede Note eine feine Linie, C kräftiger; Notennamen rechts, wo Platz ist
    const float semi = (r.getHeight() - 12) / (hi - lo);
    for (int n = (int) std::ceil (lo); n <= (int) hi; ++n)
    {
        const float y = std::round (yOf ((float) n));
        const bool c = n % 12 == 0, black = kHxNotes[n % 12][1] == '#';
        g.setColour (Colours::white.withAlpha (c ? 0.16f : (black ? 0.025f : 0.05f))); g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
        if (c) screenText (g, Rectangle<float> (r.getX() + 4, y - 11, 40, 10), hxNoteName (n), Justification::left, 8.0f);
        if (semi >= 9.0f && ! black) screenText (g, Rectangle<float> (r.getRight() - 34, y - 5, 30, 10), hxNoteName (n), Justification::centredRight, 7.0f, col::sDim.withAlpha (0.7f));
    }
    const float dx = r.getWidth() / (float) (kHist - 1);
    {   // Hauptstimme als durchgehende Linie
        Path p; bool started = false;
        for (int k = 0; k < kHist; ++k)
        {
            const float v = leadHist[(size_t) ((histPos + 1 + k) % kHist)];
            const float pv = k > 0 ? leadHist[(size_t) ((histPos + k) % kHist)] : -1.0f;
            if (v <= 0) { started = false; continue; }
            if (started && pv > 0 && std::abs (v - pv) > 5.0f) started = false;          // Sprung (Oktavfehler, neuer Ton): Linie neu ansetzen
            if (! started) { p.startNewSubPath (r.getX() + k * dx, yOf (v)); started = true; } else p.lineTo (r.getX() + k * dx, yOf (v));
        }
        g.setColour (Colours::white.withAlpha (0.55f)); g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    // Hall-Stimmen: Stärke und Helligkeit folgen dem echten Pegel jeder Stimme
    for (int j = 0; j < km::hfx::kMaxRevVoices; ++j)
        for (int k = 1; k < kHist; ++k)
        {
            const size_t a = (size_t) ((histPos + k) % kHist), b = (size_t) ((histPos + 1 + k) % kHist);
            const float v0 = revHist[(size_t) j][a], v1 = revHist[(size_t) j][b];
            if (v0 <= 0 || v1 <= 0) continue;
            const float lv = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (revLvlHist[(size_t) j][b], -60.0f) + 60.0f) / 48.0f);
            const float x0 = r.getX() + (k - 1) * dx, x1 = r.getX() + k * dx;
            g.setColour (kHxVoiceCol[j].withAlpha (0.10f + 0.20f * lv)); g.drawLine (x0, yOf (v0), x1, yOf (v1), 2.0f + 5.0f * lv);
            g.setColour (kHxVoiceCol[j].withAlpha (0.35f + 0.65f * lv)); g.drawLine (x0, yOf (v0), x1, yOf (v1), 1.2f + 1.2f * lv);
        }
    // Zeitachse (Sekunden zurück)
    const float secs = (float) kHist / 30.0f;
    for (int t = 0; t < (int) secs; t += 2)
    {
        const float x = r.getRight() - (float) t / secs * r.getWidth();
        g.setColour (Colours::white.withAlpha (0.10f)); g.fillRect (x - 0.5f, axis.getY(), 1.0f, 3.0f);
        screenText (g, Rectangle<float> (x - 20, axis.getY() + 2, 40, 10), t == 0 ? tr ("now", "jetzt") : "-" + String (t) + " s", t == 0 ? Justification::centredRight : Justification::centred, 7.0f);
    }
    // Seitenleiste: Töne der Hall-Stimmen + Kreis
    g.setColour (col::screen2); g.fillRoundedRectangle (side, 4.0f);
    auto sb = side.reduced (8, 6);
    screenText (g, sb.removeFromTop (12), tr ("REVERB VOICES", "HALL-STIMMEN"), Justification::centredLeft, 8.5f);
    const int nv = jlimit (0, km::hfx::kMaxRevVoices, m.revVoices);
    {   // hohe Stimmen oben; bei 6 Stimmen zwei Spalten
        const int cols = nv > 3 ? 2 : 1, rows = (nv + cols - 1) / cols;
        auto list = sb.removeFromTop (rows * 15.0f);
        const float cw = list.getWidth() / (float) cols;
        for (int k = 0; k < nv; ++k)
        {
            const int j = nv - 1 - k;
            const Rectangle<float> cell (list.getX() + (k % cols) * cw, list.getY() + (k / cols) * 15.0f, cw, 15.0f);
            g.setColour (kHxVoiceCol[j]); g.fillEllipse (cell.getX(), cell.getCentreY() - 4, 8, 8);
            g.setColour (col::sText); g.setFont (font (10.5f));
            g.drawText (hxNoteName ((int) std::lround (m.rNote[(size_t) j])), cell.withTrimmedLeft (12), Justification::centredLeft);
            const float db = Decibels::gainToDecibels (m.rLevel[(size_t) j], -60.0f);
            screenText (g, cell.withTrimmedRight (4), db > -59.0f ? String (roundToInt (db)) + " dB" : String ("-"), Justification::centredRight, 7.5f, col::sDim);
        }
    }
    sb.removeFromTop (4);
    const float R = jmin (sb.getWidth(), sb.getHeight()) * 0.42f; const auto c = sb.getCentre();
    g.setColour (col::sDim.withAlpha (0.35f)); g.drawEllipse (c.x - R, c.y - R, 2 * R, 2 * R, 1.0f);
    g.setColour (col::sText); g.fillEllipse (c.x - 6, c.y - 6, 12, 12);
    for (int j = 0; j < nv; ++j)
    {
        const float ang = orbit ? m.rAngle + j * MathConstants<float>::twoPi / (float) nv : (nv > 1 ? ((float) j / (nv - 1) - 0.5f) * (nv > 3 ? 2.4f : 1.8f) : 0.0f);
        const float x = c.x + std::sin (ang) * R, y = c.y - std::cos (ang) * R;
        const float lvl = jlimit (0.0f, 1.0f, m.rLevel[(size_t) j] * 60.0f);
        g.setColour (kHxVoiceCol[j].withAlpha (0.3f + 0.7f * lvl)); g.fillEllipse (x - 4 - 3 * lvl, y - 4 - 3 * lvl, 8 + 6 * lvl, 8 + 6 * lvl);
    }
}


//------------------------------------------------------------------------------
// HARMONIE-Vorlagen
void HarmonyPage::showPresetMenu()
{
    PopupMenu m;
    const auto& all = KMVocalPushProcessor::harmonyPresets();
    m.addSectionHeader ("KIESEMUSIC");
    for (int i = 0; i < (int) all.size(); ++i) if (! all[(size_t) i].suggestion) m.addItem (1 + i, all[(size_t) i].name);
    m.addSectionHeader (tr ("NEW – TO TEST", "NEU – ZUM TESTEN"));
    for (int i = 0; i < (int) all.size(); ++i) if (all[(size_t) i].suggestion) m.addItem (1 + i, all[(size_t) i].name);
    auto files = KMVocalPushProcessor::harmonyPresetFolder().findChildFiles (File::findFiles, false, "*.kmharm");
    files.sort();
    if (! files.isEmpty())
    {
        m.addSectionHeader (tr ("MY PRESETS", "EIGENE VORLAGEN"));
        for (int i = 0; i < files.size(); ++i) m.addItem (1000 + i, files[i].getFileNameWithoutExtension());
    }
    m.addSeparator();
    m.addItem (2000, tr ("Save current as …", "Aktuelle Einstellung speichern …"));
    m.addItem (2001, tr ("Open presets folder", "Vorlagen-Ordner öffnen"));
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (presetBtn), [this, files] (int id)
    {
        const auto& presets = KMVocalPushProcessor::harmonyPresets();
        if (id >= 1 && id <= (int) presets.size())
        {
            proc.applyHarmonyPreset (presets[(size_t) id - 1]);
            presetBtn.setButtonText (presets[(size_t) id - 1].name + String::fromUTF8 ("  ▾"));
        }
        else if (id >= 1000 && id < 1000 + files.size())
        {
            if (proc.loadHarmonyPresetFile (files[id - 1000])) presetBtn.setButtonText (files[id - 1000].getFileNameWithoutExtension() + String::fromUTF8 ("  ▾"));
        }
        else if (id == 2000) saveHarmonyPresetDialog();
        else if (id == 2001) KMVocalPushProcessor::harmonyPresetFolder().startAsProcess();
    });
}

void HarmonyPage::saveHarmonyPresetDialog()
{
    saveDlg = std::make_unique<AlertWindow> (tr ("Save harmony preset", "Harmonie-Vorlage speichern"),
                                             tr ("Name for the current voices, levels, positions and faders:", "Name für die aktuellen Stimmen, Pegel, Positionen und Fader:"),
                                             MessageBoxIconType::NoIcon);
    saveDlg->addTextEditor ("name", tr ("My Harmony", "Meine Harmonie"));
    saveDlg->addButton (tr ("Save", "Speichern"), 1, KeyPress (KeyPress::returnKey));
    saveDlg->addButton (tr ("Cancel", "Abbrechen"), 0, KeyPress (KeyPress::escapeKey));
    saveDlg->enterModalState (true, ModalCallbackFunction::create ([this] (int result)
    {
        if (result == 1 && saveDlg != nullptr)
        {
            const String n = saveDlg->getTextEditorContents ("name").trim();
            if (n.isNotEmpty() && proc.saveHarmonyPreset (n)) presetBtn.setButtonText (n + String::fromUTF8 ("  ▾"));
        }
        saveDlg.reset();
    }), false);
}

//==============================================================================
// MANUAL EQ: großer Knopf im KieseMusic-Verlauf mit kleiner EQ-Kurve als Symbol
void ChainPage::EqOpenButton::paintButton (juce::Graphics& g, bool hi, bool down)
{
    using namespace juce;
    auto r = getLocalBounds().toFloat().reduced (2.0f); if (down) r = r.reduced (1.0f);
    const float rr = r.getHeight() * 0.5f;
    const bool act = isActive != nullptr && isActive();
    g.setColour (kmui::col::orange.withAlpha (hi ? 0.38f : 0.24f)); g.fillRoundedRectangle (r.expanded (2.0f), rr + 2.0f);
    g.setGradientFill (kmui::brandGradient (r.getX(), r.getY(), r.getRight(), r.getBottom())); g.fillRoundedRectangle (r, rr);
    g.setColour (Colours::white.withAlpha (hi ? 0.55f : 0.32f)); g.drawRoundedRectangle (r.reduced (0.5f), rr, 1.0f);
    // Symbol: kleine EQ-Kurve mit drei Punkten
    auto ic = Rectangle<float> (r.getX() + 16.0f, r.getCentreY() - 9.0f, 34.0f, 18.0f);
    auto yAt = [] (float t) { return 0.42f * std::exp (-std::pow ((t - 0.3f) * 6.0f, 2.0f)) - 0.4f * std::exp (-std::pow ((t - 0.72f) * 8.0f, 2.0f)); };
    Path p; for (int i = 0; i <= 40; ++i) { const float t = i / 40.0f; const Point<float> q (ic.getX() + t * ic.getWidth(), ic.getCentreY() - yAt (t) * ic.getHeight());
                                         if (i == 0) p.startNewSubPath (q); else p.lineTo (q); }
    g.setColour (Colours::white.withAlpha (0.95f)); g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
    for (float t : { 0.3f, 0.72f }) g.fillEllipse (ic.getX() + t * ic.getWidth() - 3.0f, ic.getCentreY() - yAt (t) * ic.getHeight() - 3.0f, 6.0f, 6.0f);
    g.setColour (Colours::white); g.setFont (kmui::font (14.0f, true));
    g.drawText ("MANUAL EQ", r.withTrimmedLeft (34.0f), Justification::centred);
    // Zustand rechts: grüner Punkt = EQ wirkt gerade
    const auto dc = Point<float> (r.getRight() - 20.0f, r.getCentreY());
    g.setColour (act ? Colour (0xff4fe3c1) : Colours::white.withAlpha (0.35f)); g.fillEllipse (dc.x - 4.5f, dc.y - 4.5f, 9.0f, 9.0f);
    if (act) { g.setColour (Colour (0xff4fe3c1).withAlpha (0.35f)); g.drawEllipse (dc.x - 7.0f, dc.y - 7.0f, 14.0f, 14.0f, 1.2f); }
}
