#include "PluginEditor.h"
#if KM_HAS_LOGO
 #include "BinaryData.h"
#endif

using namespace juce;
using namespace kmui;

static float param (KMVocalPushProcessor& p, const String& id) { return p.apvts.getRawParameterValue (id)->load(); }

//==============================================================================
// MAIN-Meter
void MainMeters::setValues (float downDb, float upDb, float limitDb, float inPk, float outPk)
{
    down = down * 0.55f + downDb * 0.45f; up = up * 0.7f + upDb * 0.3f; lim = limitDb;
    hold = jmax (down, hold - 0.3f);
    in  = jmax (Decibels::gainToDecibels (inPk, -60.0f), in - 1.2f);
    out = jmax (Decibels::gainToDecibels (outPk, -60.0f), out - 1.2f);
    repaint();
}

void MainMeters::paint (Graphics& g)
{
    const auto& t = th();
    auto r = getLocalBounds().toFloat();
    auto grArea = r.removeFromLeft (r.getWidth() * 0.56f);
    r.removeFromLeft (4);

    // GR
    drawScreen (g, grArea, 8.0f);
    auto a = grArea.reduced (6, 8);
    auto txt = a.removeFromBottom (30);
    auto bar = a.withSizeKeepingCentre (14.0f, a.getHeight());
    const float zeroY = bar.getY() + bar.getHeight() * 0.25f;
    const float upPx = bar.getHeight() * 0.25f / 20.0f, dnPx = bar.getHeight() * 0.75f / 40.0f;
    g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (bar, 3.0f);
    g.setFont (font (8.5f, false));
    for (float d : { 20.f, 10.f, 0.f, -10.f, -20.f, -30.f, -40.f })
    {
        const float yy = d >= 0 ? zeroY - d * upPx : zeroY - d * dnPx;
        g.setColour (d == 0 ? col::sDim : Colours::white.withAlpha (0.12f));
        g.fillRect (bar.getX() - 5, yy, bar.getWidth() + 10, 1.0f);
        g.setColour (col::sDim);
        g.drawText ((d > 0 ? "+" : "") + String ((int) d), Rectangle<float> (a.getX(), yy - 5, bar.getX() - a.getX() - 6, 10), Justification::centredRight);
    }
    if (up > 0.05f)
    {
        const float hgt = jmin (20.0f, up) * upPx;
        g.setColour (col::gold); g.fillRoundedRectangle (bar.getX() + 2, zeroY - hgt, bar.getWidth() - 4, hgt, 2.0f);
    }
    if (down > 0.05f)
    {
        ColourGradient gr (col::gold, 0, zeroY, col::red, 0, zeroY + 40 * dnPx, false); gr.addColour (0.4, col::orange);
        g.setGradientFill (gr); g.fillRoundedRectangle (bar.getX() + 2, zeroY, bar.getWidth() - 4, jmin (40.0f, down) * dnPx, 2.0f);
    }
    g.setColour (col::sText); g.fillRect (bar.getX() - 2, zeroY + jmin (40.0f, hold) * dnPx - 1, bar.getWidth() + 4, 2.0f);
    g.setColour (col::sText); g.setFont (font (13.0f));
    g.drawText ("-" + String (down, 1), txt.removeFromTop (16), Justification::centred);
    g.setColour (col::gold); g.setFont (font (9.0f, false));
    g.drawText ("GR  +" + String (up, 1) + " UP", txt, Justification::centred);

    // IN / OUT
    auto drawLvl = [&] (Rectangle<float> rr, float db, const String& name)
    {
        auto lab = rr.removeFromBottom (14);
        g.setColour (t.text.withAlpha (0.8f)); g.setFont (font (9.0f)); g.drawText (name, lab, Justification::centred);
        auto b = rr.withSizeKeepingCentre (8.0f, rr.getHeight());
        g.setColour (darkFlag() ? Colours::black.withAlpha (0.55f) : Colour (0xffc9cad0)); g.fillRoundedRectangle (b, 4.0f);
        const float tt = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setGradientFill (ColourGradient (col::red, 0, b.getY(), col::gold, 0, b.getBottom(), false));
        g.fillRoundedRectangle (b.withTop (b.getBottom() - b.getHeight() * tt), 4.0f);
    };
    auto inR = r.removeFromLeft (r.getWidth() * 0.5f);
    drawLvl (inR, in, "IN");
    drawLvl (r, out, lim > 0.1f ? "LIM" : "OUT");
}

//==============================================================================
// Seite 1
ChainPage::ChainPage (KMVocalPushProcessor& p)
    : proc (p),
      cleanPower (p.apvts, pid::cleanOn),
      lift (p.apvts, pid::lift, "LIFT QUIET\nSYLLABLES"), tame (p.apvts, pid::tame, "TAME LOUD\nSYLLABLES"),
      deess (p.apvts, pid::deess, "DE-ESSER"), deharsh (p.apvts, pid::deharsh, "DE-HARSH"), dereverb (p.apvts, pid::dereverb, "DE-REVERB"),
      push (p.apvts, pid::push, "PUSH", 15.0f), gain (p.apvts, pid::gain, "GAIN"), tone (p.apvts, pid::tone, "TONE"),
      body (p.apvts, pid::body, "BODY"), mix (p.apvts, pid::mix, "MIX"),
      limiter (p.apvts, pid::limiter, "LIMITER"),
      colorPower (p.apvts, pid::colorOn),
      satScreen (p.apvts, pid::satType, choices::sat), lofiScreen (p.apvts, pid::lofiType, choices::lofi),
      satAmt (p.apvts, pid::satAmt, "SATURATION"), lofiAmt (p.apvts, pid::lofiAmt, "LOFI AMOUNT"), width (p.apvts, pid::width, "DOUBLER"),
      spacePower (p.apvts, pid::spaceOn),
      dlyOn (p.apvts, pid::dlyOn, "ON"), revOn (p.apvts, pid::revOn, "ON"),
      dlyScreen (p.apvts, pid::dlyType, choices::dly), revScreen (p.apvts, pid::revType, choices::rev),
      dlyDiv (p.apvts, pid::dlyDiv, choices::div),
      dlyFb (p.apvts, pid::dlyFb, "FEEDBACK"), dlyMix (p.apvts, pid::dlyMix, "MIX"), dlyDuck (p.apvts, pid::dlyDuck, "DUCKING"), dlyWidth (p.apvts, pid::dlyWidth, "WIDTH"),
      revSize (p.apvts, pid::revSize, "SIZE"), revMix (p.apvts, pid::revMix, "MIX"), revDuck (p.apvts, pid::revDuck, "DUCKING")
{
    for (auto* c : std::initializer_list<Component*> { &cleanPower, &riderScreen, &deessScreen, &harshScreen, &dereverbScreen, &lift, &tame, &deess, &deharsh, &dereverb,
                                                       &push, &gain, &tone, &body, &mix, &limiter, &meters,
                                                       &colorPower, &satScreen, &lofiScreen, &satAmt, &lofiAmt, &width,
                                                       &spacePower, &dlyOn, &revOn, &dlyScreen, &revScreen, &dlyDiv, &dlyFb, &dlyMix, &dlyDuck, &dlyWidth,
                                                       &revSize, &revMix, &revDuck, &dlyDuckScreen, &revDuckScreen })
        addAndMakeVisible (c);

    lift.setTooltip ("Macht leise Silben lauter");
    tame.setTooltip ("Macht laute Silben leiser");
    deharsh.setTooltip ("Dynamischer Resonanz-Unterdruecker: senkt nur stechende Resonanzen ab");
    dereverb.setTooltip ("Nimmt Raumklang aus der Aufnahme");
    tone.setTooltip ("WARM - SMOOTH - NEUTRAL - PRESENCE - AIR");
    body.setTooltip ("+ Fuelle  /  - Boxiness und Droehnen entfernen");
    dlyDuck.setTooltip ("Drueckt das Delay runter, solange gesungen wird");
    revDuck.setTooltip ("Drueckt den Hall runter, solange gesungen wird");
    dlyWidth.setTooltip ("Stereobreite des Delays (50 % = normal)");

    // --- Live-Grafiken
    riderScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const float mid = r.getCentreY();
        g.setColour (Colours::white.withAlpha (0.1f)); g.fillRect (r.getX(), mid, r.getWidth(), 1.0f);
        Path up, dn; const int n = (int) riderHist.size();
        up.startNewSubPath (r.getX(), mid); dn.startNewSubPath (r.getX(), mid);
        for (int i = 0; i < n; ++i)
        {
            const float v = riderHist[(size_t) ((riderPos + i) % n)];
            const float x = r.getX() + r.getWidth() * i / (n - 1);
            const float y = mid - jlimit (-1.0f, 1.0f, v / 14.0f) * r.getHeight() * 0.48f;
            up.lineTo (x, jmin (y, mid)); dn.lineTo (x, jmax (y, mid));
        }
        up.lineTo (r.getRight(), mid); dn.lineTo (r.getRight(), mid);
        g.setColour (col::gold.withAlpha (0.8f)); g.fillPath (up);
        g.setColour (col::red.withAlpha (0.85f)); g.fillPath (dn);
        screenText (g, r, "LIFT", Justification::topLeft); screenText (g, r, "TAME", Justification::bottomLeft);
        const float cur = riderHist[(size_t) ((riderPos + n - 1) % n)];
        screenText (g, r, (cur >= 0 ? "+" : "") + String (cur, 1) + " dB", Justification::topRight, 9.5f, col::sText);
    };
    deessScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        drawBar (g, r.withSizeKeepingCentre (r.getWidth() - 8, 6), deessV / 15.0f);
        screenText (g, r, "-" + String (deessV, 1) + " dB", Justification::topRight);
    };
    harshScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const int n = (int) harsh.size();
        auto area = r.withTrimmedBottom (10);
        float v[km::DeHarsh::kBands];
        for (int i = 0; i < n; ++i) v[i] = harsh[(size_t) i] / 18.0f;
        const float w = area.getWidth() / n;
        for (int i = 0; i < n; ++i)
        {
            g.setColour (Colours::white.withAlpha (0.06f)); g.fillRect (area.getX() + i * w + 0.5f, area.getY(), w - 1.0f, area.getHeight());
            if (v[i] > 0.01f)
            {
                g.setColour (brand (0.3f + 0.7f * v[i]).withAlpha (0.9f));
                g.fillRect (area.getX() + i * w + 0.5f, area.getY(), w - 1.0f, area.getHeight() * jmin (1.0f, v[i]));
            }
        }
        // Kontur (von oben hängend = Absenkung)
        Path p; p.startNewSubPath (area.getX(), area.getY());
        for (int i = 0; i < n; ++i) p.lineTo (area.getX() + (i + 0.5f) * w, area.getY() + area.getHeight() * jmin (1.0f, v[i]));
        p.lineTo (area.getRight(), area.getY());
        g.setColour (col::gold); g.strokePath (p, PathStrokeType (1.2f));
        auto lab = r.removeFromBottom (10);
        screenText (g, lab, "1k", Justification::centredLeft, 8.5f); screenText (g, lab, "4k", Justification::centred, 8.5f); screenText (g, lab, "15k", Justification::centredRight, 8.5f);
    };
    dereverbScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        Path orig, proc2; orig.startNewSubPath (r.getX(), r.getBottom()); proc2.startNewSubPath (r.getX(), r.getBottom());
        const float amt = param (proc, pid::dereverb) / 100.0f;
        for (int i = 0; i <= 50; ++i)
        {
            const float tt = i / 50.0f;
            const float e = tt < 0.15f ? tt / 0.15f : std::exp (-(tt - 0.15f) * 5.0f);
            const float e2 = tt < 0.15f ? e : e * std::exp (-(tt - 0.15f) * 12.0f * amt);
            orig.lineTo (r.getX() + tt * r.getWidth(), r.getBottom() - e * r.getHeight() * 0.9f);
            proc2.lineTo (r.getX() + tt * r.getWidth(), r.getBottom() - e2 * r.getHeight() * 0.9f);
        }
        orig.lineTo (r.getRight(), r.getBottom()); proc2.lineTo (r.getRight(), r.getBottom());
        g.setColour (Colours::white.withAlpha (0.12f)); g.fillPath (orig);
        g.setGradientFill (ColourGradient (col::gold, r.getX(), r.getY(), col::red, r.getRight(), r.getBottom(), false)); g.fillPath (proc2);
        screenText (g, r, "-" + String (dereverbV, 1) + " dB", Justification::topRight);
    };
    satScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r, int type)
    {
        const float amt = param (proc, pid::satAmt) / 100.0f;
        auto box = r.withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight() * 1.6f), r.getHeight());
        g.setColour (Colours::white.withAlpha (0.08f));
        g.fillRect (box.getX(), box.getCentreY(), box.getWidth(), 1.0f); g.fillRect (box.getCentreX(), box.getY(), 1.0f, box.getHeight());
        Path p;
        for (int i = 0; i <= 60; ++i)
        {
            const double x = -1.0 + 2.0 * i / 60.0;
            double y;
            if (type == km::Saturator::PopEdge) y = x + 0.25 * amt * std::sin (x * 9.0) * std::abs (x);
            else { const double gg = km::dbToGain (20.0 * amt); y = km::Saturator::shape (type, x * gg * 1.5) / std::max (0.6, km::Saturator::shape (type, gg * 1.5)); }
            const auto pt = Point<float> (box.getX() + (float) (i / 60.0) * box.getWidth(), box.getCentreY() - (float) jlimit (-1.0, 1.0, y) * box.getHeight() * 0.45f);
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (brand (amt).withAlpha (0.35f + 0.65f * jlimit (0.0f, 1.0f, satV * 12.0f + amt * 0.4f)));
        g.strokePath (p, PathStrokeType (2.0f));
    };
    lofiScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r, int type)
    {
        static const float lo[] = { 0, 0.18f, 0.12f, 0.15f, 0.25f, 0.30f }, hi[] = { 1, 0.55f, 0.68f, 0.6f, 0.45f, 0.5f };
        if (type == 0) { screenText (g, r, "BYPASS", Justification::centred, 11.0f); return; }
        Path p; p.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i <= 60; ++i)
        {
            const float x = i / 60.0f;
            const float w = (x > lo[type] && x < hi[type]) ? std::sin ((x - lo[type]) / (hi[type] - lo[type]) * MathConstants<float>::pi) : 0.0f;
            p.lineTo (r.getX() + x * r.getWidth(), r.getBottom() - std::pow (w, 0.6f) * r.getHeight() * (0.4f + 0.6f * jlimit (0.0f, 1.0f, lofiV * 8.0f)));
        }
        p.lineTo (r.getRight(), r.getBottom()); p.closeSubPath();
        g.setGradientFill (ColourGradient (col::gold.withAlpha (0.9f), r.getX(), r.getY(), col::red.withAlpha (0.4f), r.getX(), r.getBottom(), false));
        g.fillPath (p);
        if (type == 3 || type == 4)   // Raum-Typen: Partikel
        {
            Random rnd (7);
            for (int i = 0; i < 24; ++i)
            {
                const float x = std::fmod (rnd.nextFloat() + ph * 0.02f * (1 + i % 3), 1.0f);
                g.setColour (Colours::white.withAlpha (0.15f + 0.25f * rnd.nextFloat()));
                g.fillEllipse (r.getX() + x * r.getWidth(), r.getY() + rnd.nextFloat() * r.getHeight() * 0.7f, 2, 2);
            }
        }
    };
    dlyScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r, int type)
    {
        const bool on = param (proc, pid::dlyOn) > 0.5f;
        const float fb = param (proc, pid::dlyFb) / 100.0f;
        const int taps = type == km::TempoDelay::Slapback ? 2 : 7;
        for (int i = 0; i < taps; ++i)
        {
            const float amp = std::pow (jmax (0.06f, fb * 0.9f), (float) i) * (on ? 1.0f : 0.3f) * (0.8f + 0.2f * jlimit (0.0f, 1.0f, dlyV * 25.0f));
            const float x = r.getX() + r.getWidth() * (i + 0.5f) / taps;
            const float h = r.getHeight() * 0.45f * amp;
            const bool left = (type == km::TempoDelay::PingPong) ? (i % 2 == 0) : true;
            g.setColour (brand ((float) i / taps).withAlpha (on ? 0.95f : 0.35f));
            if (type == km::TempoDelay::PingPong) g.fillRoundedRectangle (x - 3, left ? r.getCentreY() - h : r.getCentreY(), 6, h, 2.0f);
            else g.fillRoundedRectangle (x - 3, r.getCentreY() - h, 6, h * 2, 2.0f);
        }
        screenText (g, r, String (proc.meters.bpm.load(), 0) + " BPM", Justification::topRight, 9.0f);
    };
    revScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r, int type)
    {
        const bool on = param (proc, pid::revOn) > 0.5f;
        static const float lens[] = { 0.25f, 0.55f, 0.75f, 0.45f, 1.0f };
        const float len = lens[jlimit (0, 4, type)] * (0.4f + 0.6f * param (proc, pid::revSize) / 100.0f);
        Path p; p.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i <= 60; ++i)
        {
            const float tt = i / 60.0f;
            const float y = (tt < 0.04f ? tt / 0.04f : std::exp (-(tt - 0.04f) / (0.25f * len))) * (0.7f + 0.3f * jlimit (0.0f, 1.0f, revV * 40.0f));
            p.lineTo (r.getX() + tt * r.getWidth(), r.getBottom() - y * r.getHeight() * 0.9f);
        }
        p.lineTo (r.getRight(), r.getBottom()); p.closeSubPath();
        g.setGradientFill (ColourGradient (col::gold.withAlpha (on ? 0.9f : 0.25f), r.getX(), r.getY(), col::red.withAlpha (on ? 0.3f : 0.08f), r.getRight(), r.getBottom(), false));
        g.fillPath (p);
    };
    dlyDuckScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r) { drawBar (g, r.withSizeKeepingCentre (r.getWidth() - 8, 6), dlyDuckV / 20.0f); screenText (g, r, "-" + String (dlyDuckV, 0) + " dB", Justification::topRight); };
    revDuckScreen.drawVisual = [this] (Graphics& g, Rectangle<float> r) { drawBar (g, r.withSizeKeepingCentre (r.getWidth() - 8, 6), revDuckV / 20.0f); screenText (g, r, "-" + String (revDuckV, 0) + " dB", Justification::topRight); };
}

void ChainPage::dim (std::initializer_list<Component*> cs, bool on)
{
    for (auto* c : cs) c->setAlpha (on ? 1.0f : 0.4f);
}

void ChainPage::paint (Graphics& g)
{
    const auto& t = th();
    for (auto r : { cardDyn, cardRes, cardMain, cardColor, cardDly, cardRev }) drawCard (g, r.toFloat());

    // Sektions-Titel mit Verlaufslinie
    auto section = [&] (int x0, int x1, const String& name)
    {
        auto r = Rectangle<float> ((float) x0, 70.0f, (float) (x1 - x0), 18.0f);
        g.setColour (t.text); g.setFont (font (13.0f));
        g.drawText (name, r, Justification::centred);
        const float tw = 12.0f + name.length() * 8.5f;
        g.setGradientFill (ColourGradient (col::gold, r.getCentreX() - tw * 0.5f, 0, col::red, r.getCentreX() + tw * 0.5f, 0, false));
        g.fillRoundedRectangle (r.getCentreX() - tw * 0.5f, r.getBottom() + 2, tw, 2.0f, 1.0f);
    };
    section (cardDyn.getX(), cardRes.getRight(), "CLEAN UP");
    section (cardMain.getX(), cardMain.getRight(), "MAIN");
    section (cardColor.getX(), cardColor.getRight(), "COLOR");
    section (cardDly.getX(), cardRev.getRight(), "SPACE");

    auto cardTitle = [&] (Rectangle<int> c, const String& s)
    {
        g.setColour (t.dim); g.setFont (font (11.0f));
        g.drawText (s, c.getX(), c.getY() + 10, c.getWidth(), 16, Justification::centred);
    };
    cardTitle (cardDyn, "DYNAMICS"); cardTitle (cardRes, "RESONANCE"); cardTitle (cardMain, "PUSH COMPRESSOR");
    cardTitle (cardColor, "SATURATION / LOFI"); cardTitle (cardDly, "DELAY"); cardTitle (cardRev, "REVERB");

    // Mulde hinter PUSH
    drawWell (g, push.getBounds().toFloat().expanded (10, 6), 30.0f);
    g.setColour (t.dim); g.setFont (font (9.0f, false));
    g.drawText ("UPWARD + DOWNWARD  |  LOOKAHEAD", push.getBounds().getX(), push.getBounds().getBottom() + 4, push.getWidth(), 12, Justification::centred);
}

void ChainPage::resized()
{
    const int top = 96, h = getHeight() - top - 30;
    cardDyn   = { 16, top, 195, h };
    cardRes   = { 221, top, 195, h };
    cardMain  = { 430, top, 320, h };
    cardColor = { 764, top, 205, h };
    cardDly   = { 983, top, 195, h };
    cardRev   = { 1188, top, 196, h };

    // Power-Schalter neben den Sektionstiteln
    cleanPower.setBounds (cardDyn.getX() + 6, 66, 24, 24);
    colorPower.setBounds (cardColor.getX() + 6, 66, 24, 24);
    spacePower.setBounds (cardDly.getX() + 6, 66, 24, 24);

    // DYNAMICS
    { auto c = cardDyn.reduced (12, 0); int y = cardDyn.getY() + 34;
      riderScreen.setBounds (c.getX(), y, c.getWidth(), 104); y += 114;
      lift.setBounds (c.getX(), y, c.getWidth() / 2, 250); tame.setBounds (c.getX() + c.getWidth() / 2, y, c.getWidth() / 2, 250); y += 260;
      deessScreen.setBounds (c.getX(), y, c.getWidth(), 40); y += 48;
      deess.setBounds (c.withY (y).withHeight (cardDyn.getBottom() - y - 10).withSizeKeepingCentre (120, jmin (130, cardDyn.getBottom() - y - 10))); }
    // RESONANCE
    { auto c = cardRes.reduced (12, 0); int y = cardRes.getY() + 34;
      harshScreen.setBounds (c.getX(), y, c.getWidth(), 150); y += 158;
      deharsh.setBounds (c.getX() + (c.getWidth() - 130) / 2, y, 130, 140); y += 150;
      dereverbScreen.setBounds (c.getX(), y, c.getWidth(), 78); y += 86;
      dereverb.setBounds (c.getX() + (c.getWidth() - 120) / 2, y, 120, jmin (135, cardRes.getBottom() - y - 10)); }
    // MAIN
    { auto c = cardMain.reduced (14, 0); int y = cardMain.getY() + 40;
      limiter.setBounds (cardMain.getRight() - 84, cardMain.getY() + 8, 72, 20);
      push.setBounds (c.getX() + (c.getWidth() - 240) / 2, y + 4, 240, 250); y += 280;
      auto lower = Rectangle<int> (c.getX(), y, c.getWidth(), cardMain.getBottom() - y - 12);
      auto mtr = lower.removeFromRight (108);
      meters.setBounds (mtr);
      const int kw = lower.getWidth() / 2, kh = lower.getHeight() / 2;
      gain.setBounds (lower.getX(), lower.getY(), kw, kh); tone.setBounds (lower.getX() + kw, lower.getY(), kw, kh);
      body.setBounds (lower.getX(), lower.getY() + kh, kw, kh); mix.setBounds (lower.getX() + kw, lower.getY() + kh, kw, kh); }
    // COLOR
    { auto c = cardColor.reduced (12, 0); int y = cardColor.getY() + 34;
      satScreen.setBounds (c.getX(), y, c.getWidth(), 100); y += 106;
      satAmt.setBounds (c.getX() + (c.getWidth() - 120) / 2, y, 120, 124); y += 132;
      lofiScreen.setBounds (c.getX(), y, c.getWidth(), 100); y += 106;
      const int rest = cardColor.getBottom() - y - 10;
      lofiAmt.setBounds (c.getX(), y, c.getWidth() / 2, jmin (rest, 130));
      width.setBounds (c.getX() + c.getWidth() / 2, y, c.getWidth() / 2, jmin (rest, 130)); }
    // DELAY
    { auto c = cardDly.reduced (12, 0); int y = cardDly.getY() + 34;
      dlyOn.setBounds (cardDly.getRight() - 58, cardDly.getY() + 8, 46, 20);
      dlyScreen.setBounds (c.getX(), y, c.getWidth(), 110); y += 118;
      dlyDiv.setBounds (c.getX() + 20, y, c.getWidth() - 40, 24); y += 32;
      const int kw = c.getWidth() / 2;
      dlyFb.setBounds (c.getX(), y, kw, 128); dlyMix.setBounds (c.getX() + kw, y, kw, 128); y += 134;
      dlyDuck.setBounds (c.getX(), y, kw, 128); dlyWidth.setBounds (c.getX() + kw, y, kw, 128); y += 140;
      dlyDuckScreen.setBounds (c.getX(), y, c.getWidth(), 40); }
    // REVERB
    { auto c = cardRev.reduced (12, 0); int y = cardRev.getY() + 34;
      revOn.setBounds (cardRev.getRight() - 58, cardRev.getY() + 8, 46, 20);
      revScreen.setBounds (c.getX(), y, c.getWidth(), 110); y += 150;
      revSize.setBounds (c.getX() + (c.getWidth() - 130) / 2, y, 130, 134); y += 140;
      const int kw = c.getWidth() / 2;
      revMix.setBounds (c.getX(), y, kw, 128); revDuck.setBounds (c.getX() + kw, y, kw, 128); y += 140;
      revDuckScreen.setBounds (c.getX(), y, c.getWidth(), 40); }
}

void ChainPage::tick (float phase)
{
    ph = phase;
    auto& m = proc.meters;
    riderHist[(size_t) riderPos] = m.rider.load(); riderPos = (riderPos + 1) % (int) riderHist.size();
    for (size_t i = 0; i < harsh.size(); ++i) harsh[i] = harsh[i] * 0.5f + m.harsh[i].load() * 0.5f;
    deessV = deessV * 0.6f + m.deess.load() * 0.4f;
    dereverbV = dereverbV * 0.7f + m.dereverb.load() * 0.3f;
    satV = m.sat.load(); lofiV = m.lofi.load();
    dlyV = m.dly.load(); dlyDuckV = dlyDuckV * 0.7f + m.dlyDuck.load() * 0.3f;
    revV = m.rev.load(); revDuckV = revDuckV * 0.7f + m.revDuck.load() * 0.3f;
    meters.setValues (m.grDown.load(), m.up.load(), m.limit.load(), m.inPeak.load(), m.outPeak.load());

    const bool cOn = param (proc, pid::cleanOn) > 0.5f, kOn = param (proc, pid::colorOn) > 0.5f, sOn = param (proc, pid::spaceOn) > 0.5f;
    dim ({ &riderScreen, &deessScreen, &harshScreen, &dereverbScreen, &lift, &tame, &deess, &deharsh, &dereverb }, cOn);
    dim ({ &satScreen, &lofiScreen, &satAmt, &lofiAmt, &width }, kOn);
    const bool dOn = sOn && param (proc, pid::dlyOn) > 0.5f, rOn = sOn && param (proc, pid::revOn) > 0.5f;
    dim ({ &dlyScreen, &dlyDiv, &dlyFb, &dlyMix, &dlyDuck, &dlyWidth, &dlyDuckScreen }, dOn);
    dim ({ &revScreen, &revSize, &revMix, &revDuck, &revDuckScreen }, rOn);
    dlyDiv.setEnabled ((int) param (proc, pid::dlyType) != km::TempoDelay::Slapback);

    for (auto* c : std::initializer_list<Component*> { &riderScreen, &deessScreen, &harshScreen, &dereverbScreen, &satScreen, &lofiScreen,
                                                       &dlyScreen, &revScreen, &dlyDuckScreen, &revDuckScreen })
        c->repaint();
}

//==============================================================================
// Seite 2: CREATIVE
CreativePage::CreativePage (KMVocalPushProcessor& p)
    : proc (p), revDiv (p.apvts, pid::cRevDiv, choices::revDiv)
{
    const String ids[6]    = { pid::cSub, pid::cChoir, pid::cBreath, pid::cFreeze, pid::cReverse, pid::cStadium };
    const String titles[6] = { "WIDE SUB-OCTAVE", "KINDERCHOR", "BREATHING STEREO", "SPECTRAL FREEZE", "REVERSE HALL", "STADIUM CHANT" };
    const String texts[6]  = {
        String::fromUTF8 ("Eine Oktave tiefer, Formanten bleiben natürlich. Weit links/rechts, gefiltert 200 Hz - 4,5 kHz. Macht die Stimme größer und voller."),
        String::fromUTF8 ("Sechs Stimmen eine Oktave höher, kindlich statt Schlumpf. Eigene Tonhöhen-Glättung: folgt der Melodie, nicht jedem Wackler."),
        String::fromUTF8 ("Hauchanteil der Stimme spektral nachgebildet und breit verteilt. Mehr Intimität und Air, ohne Zischeln."),
        String::fromUTF8 ("Gehaltene Vokale werden automatisch eingefroren und schweben als leiser, tonaler Teppich weiter."),
        String::fromUTF8 ("Rückwärts anschwellender Hall, der genau zum Wortanfang endet. Länge synchron zum Tempo."),
        String::fromUTF8 ("16 Stimmen in Unisono und Oktave tiefer, jede mit eigenem Timing und Timbre, in einem großen Stadion-Raum.") };

    for (int i = 0; i < 6; ++i)
    {
        auto& c = cards[(size_t) i];
        c.title = titles[i]; c.text = texts[i];
        c.screen = std::make_unique<VisualScreen> ("");
        c.fader = std::make_unique<Fader> (p.apvts, ids[i], "LEVEL");
        addAndMakeVisible (*c.screen); addAndMakeVisible (*c.fader);
    }
    addAndMakeVisible (revDiv);

    // Animierte Grafiken
    cards[0].screen->drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const float a = jlimit (0.0f, 1.0f, lv[0] * 6.0f) * 0.8f + 0.2f;
        for (int k = 0; k < 2; ++k)
        {
            Path p; const float side = k == 0 ? -1.0f : 1.0f;
            for (int i = 0; i <= 80; ++i)
            {
                const float x = i / 80.0f;
                const float y = std::sin (x * 6.28f * 1.5f + ph * 0.25f * side) * a * 0.35f;
                const Point<float> pt (r.getCentreX() + side * x * r.getWidth() * 0.48f, r.getCentreY() + y * r.getHeight());
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            g.setColour (brand (0.2f + 0.3f * k).withAlpha (0.9f)); g.strokePath (p, PathStrokeType (2.5f));
        }
        Path main; for (int i = 0; i <= 80; ++i) { const float x = i / 80.0f; const Point<float> pt (r.getX() + x * r.getWidth(), r.getCentreY() + std::sin (x * 6.28f * 3 + ph * 0.3f) * r.getHeight() * 0.12f); if (i == 0) main.startNewSubPath (pt); else main.lineTo (pt); }
        g.setColour (Colours::white.withAlpha (0.35f)); g.strokePath (main, PathStrokeType (1.2f));
        screenText (g, r, "-12", Justification::topLeft, 9.5f, col::sText);
    };
    cards[1].screen->drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const float a = jlimit (0.0f, 1.0f, lv[1] * 6.0f);
        for (int i = 0; i < 6; ++i)
        {
            const float x = r.getX() + r.getWidth() * (0.12f + 0.152f * i);
            const float bob = std::sin (ph * 0.2f + i * 1.3f) * 4.0f * (0.3f + a);
            const float y = r.getCentreY() + (i % 2 ? 6.0f : -6.0f) + bob;
            const float s = 10.0f + 3.0f * a;
            g.setColour (brand (i / 6.0f).withAlpha (0.35f + 0.65f * a)); g.fillEllipse (x - s * 0.5f, y - s, s, s);
            g.fillRoundedRectangle (x - s * 0.6f, y + 1, s * 1.2f, s * 1.1f, 4.0f);
        }
        screenText (g, r, "+12", Justification::topLeft, 9.5f, col::sText);
    };
    cards[2].screen->drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const float a = jlimit (0.0f, 1.0f, lv[2] * 25.0f);
        Random rnd (3);
        for (int i = 0; i < 60; ++i)
        {
            const float sp = 0.3f + rnd.nextFloat();
            const float tpos = std::fmod (rnd.nextFloat() + ph * 0.01f * sp, 1.0f);
            const float side = (i % 2) ? 1.0f : -1.0f;
            const float x = r.getCentreX() + side * tpos * r.getWidth() * 0.5f;
            const float y = r.getCentreY() + (rnd.nextFloat() - 0.5f) * r.getHeight() * (0.3f + 0.6f * tpos);
            g.setColour (col::gold.withAlpha ((1.0f - tpos) * (0.15f + 0.75f * a)));
            g.fillEllipse (x, y, 2.5f, 2.5f);
        }
    };
    cards[3].screen->drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const float env = lv[3];
        Random rnd (11);
        const int n = 28; const float w = r.getWidth() / n;
        for (int i = 0; i < n; ++i)
        {
            const float base = std::pow (rnd.nextFloat(), 2.0f) * (i % 7 == 2 ? 1.0f : 0.5f);
            const float hgt = r.getHeight() * 0.85f * base * (0.15f + 0.85f * env) * (1.0f + 0.05f * std::sin (ph * 0.1f + i));
            g.setColour (Colour (0xffbfe6ff).interpolatedWith (col::gold, 0.5f).withAlpha (0.3f + 0.6f * env));
            g.fillRect (r.getX() + i * w + 1, r.getBottom() - hgt, w - 2, hgt);
        }
        // Halte-Fortschritt
        auto ring = Rectangle<float> (18, 18).withPosition (r.getRight() - 20, r.getY() + 2);
        Path arc; arc.addCentredArc (ring.getCentreX(), ring.getCentreY(), 7, 7, 0, 0, MathConstants<float>::twoPi * freezeHold, true);
        g.setColour (col::orange); g.strokePath (arc, PathStrokeType (2.0f));
        screenText (g, r, env > 0.05f ? "FROZEN" : "WAITING FOR HELD NOTE", Justification::topLeft, 9.0f, env > 0.05f ? col::sText : col::sDim);
    };
    cards[4].screen->drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        Path p; p.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i <= 60; ++i) { const float tt = i / 60.0f; p.lineTo (r.getX() + tt * r.getWidth() * 0.8f, r.getBottom() - std::pow (tt, 2.5f) * r.getHeight() * 0.85f); }
        p.lineTo (r.getX() + r.getWidth() * 0.8f, r.getBottom()); p.closeSubPath();
        g.setGradientFill (ColourGradient (col::red.withAlpha (0.2f), r.getX(), r.getBottom(), col::gold.withAlpha (0.4f + 0.6f * jlimit (0.0f, 1.0f, lv[4] * 30.0f)), r.getX() + r.getWidth() * 0.8f, r.getY(), false));
        g.fillPath (p);
        g.setColour (col::sText); g.fillRect (r.getX() + r.getWidth() * 0.8f, r.getY(), 2.0f, r.getHeight());
        screenText (g, r.withLeft (r.getX() + r.getWidth() * 0.8f + 4), "WORD", Justification::centredLeft, 9.0f, col::sText);
        screenText (g, r, latencyMs > 10 ? "LATENCY " + String (latencyMs) + " ms" : "NO LATENCY (OFF)", Justification::topLeft, 9.0f);
    };
    cards[5].screen->drawVisual = [this] (Graphics& g, Rectangle<float> r)
    {
        const float a = jlimit (0.0f, 1.0f, lv[5] * 5.0f);
        Random rnd (5);
        for (int row = 0; row < 4; ++row)
            for (int i = 0; i < 16; ++i)
            {
                const float x = r.getX() + r.getWidth() * (i + 0.5f + (row % 2) * 0.5f) / 16.5f;
                const float wave = std::sin (ph * 0.25f - i * 0.5f + row) * 3.0f * a;
                const float y = r.getY() + r.getHeight() * (0.25f + 0.2f * row) - wave - 2.0f * std::cos ((x - r.getCentreX()) / r.getWidth() * 3.0f);
                g.setColour (brand (row / 4.0f).withAlpha ((0.25f + 0.6f * a) * (0.6f + 0.4f * rnd.nextFloat())));
                g.fillEllipse (x - 2.5f, y - 2.5f, 5.0f, 5.0f);
            }
    };
}

void CreativePage::paint (Graphics& g)
{
    const auto& t = th();
    g.setColour (t.text); g.setFont (font (13.0f));
    g.drawText ("CREATIVE LAYERS", 0, 70, getWidth(), 18, Justification::centred);
    g.setGradientFill (ColourGradient (col::gold, getWidth() * 0.5f - 70, 0, col::red, getWidth() * 0.5f + 70, 0, false));
    g.fillRoundedRectangle (getWidth() * 0.5f - 70, 90, 140, 2, 1);

    for (auto& c : cards)
    {
        drawCard (g, c.bounds.toFloat());
        g.setColour (t.text); g.setFont (font (12.0f));
        g.drawText (c.title, c.bounds.getX(), c.bounds.getY() + 10, c.bounds.getWidth(), 18, Justification::centred);
        g.setColour (t.dim); g.setFont (font (10.5f, false));
        g.drawFittedText (c.text, Rectangle<int> (c.bounds.getX() + 14, c.bounds.getY() + 214, c.bounds.getWidth() - 28, 70), Justification::centredTop, 5, 0.9f);
    }
    auto& r = cards[4].bounds;
    g.setColour (t.dim); g.setFont (font (9.5f));
    g.drawText ("LENGTH", r.getX(), r.getBottom() - 70, r.getWidth(), 12, Justification::centred);
}

void CreativePage::resized()
{
    const int top = 100, h = getHeight() - top - 30, gap = 12;
    const int w = (getWidth() - 32 - 5 * gap) / 6;
    for (int i = 0; i < 6; ++i)
    {
        auto& c = cards[(size_t) i];
        c.bounds = { 16 + i * (w + gap), top, w, h };
        c.screen->setBounds (c.bounds.getX() + 12, top + 36, w - 24, 168);
        const int fb = (i == 4) ? 80 : 20;
        c.fader->setBounds (c.bounds.getX() + (w - 90) / 2, top + 292, 90, h - 292 - fb);
    }
    revDiv.setBounds (cards[4].bounds.getX() + 20, cards[4].bounds.getBottom() - 54, cards[4].bounds.getWidth() - 40, 24);
}

void CreativePage::tick (float phase)
{
    ph = phase;
    auto& m = proc.meters;
    lv[0] = m.cSub.load(); lv[1] = m.cChoir.load(); lv[2] = m.cBreath.load(); lv[3] = m.cFreeze.load(); lv[4] = m.cReverse.load(); lv[5] = m.cStadium.load();
    freezeHold = m.cFreezeHold.load(); pitch = m.pitch.load(); latencyMs = m.latencyMs.load();
    const String ids[6] = { pid::cSub, pid::cChoir, pid::cBreath, pid::cFreeze, pid::cReverse, pid::cStadium };
    for (int i = 0; i < 6; ++i)
    {
        cards[(size_t) i].screen->setAlpha (param (proc, ids[i]) > 0.5f ? 1.0f : 0.55f);
        cards[(size_t) i].screen->repaint();
    }
}

//==============================================================================
void ThemeButton::paintButton (Graphics& g, bool hi, bool)
{
    const auto& t = th();
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (t.well); g.fillEllipse (r);
    g.setColour (hi ? col::orange : t.edge); g.drawEllipse (r, 1.0f);
    auto c = r.getCentre();
    if (darkFlag())   // Mond
    {
        g.setColour (col::gold); g.fillEllipse (c.x - 6, c.y - 6, 12, 12);
        g.setColour (t.well); g.fillEllipse (c.x - 2, c.y - 8, 11, 11);
    }
    else              // Sonne
    {
        g.setColour (col::orange); g.fillEllipse (c.x - 4.5f, c.y - 4.5f, 9, 9);
        for (int i = 0; i < 8; ++i)
        {
            const float a = i * MathConstants<float>::twoPi / 8;
            g.drawLine (c.x + std::sin (a) * 7, c.y - std::cos (a) * 7, c.x + std::sin (a) * 9.5f, c.y - std::cos (a) * 9.5f, 1.5f);
        }
    }
}

//==============================================================================
KMVocalPushEditor::Content::Content (KMVocalPushProcessor& p, kmui::LookAndFeel& l)
    : proc (p), lnf (l), chain (p), creative (p)
{
   #if KM_HAS_LOGO
    logo = ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
   #endif
    for (auto* c : std::initializer_list<Component*> { &chain, &creative, &pageChain, &pageCreative, &themeBtn, &presetBox, &prev, &next, &save })
        addAndMakeVisible (c);

    pageChain.onClick = [this] { showPage (0); };
    pageCreative.onClick = [this] { showPage (1); };
    themeBtn.onClick = [this] { toggleTheme(); };
    themeBtn.setTooltip ("Light / Dark Mode");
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
    chain.setVisible (i == 0); creative.setVisible (i == 1);
    pageChain.setToggleState (i == 0, dontSendNotification);
    pageCreative.setToggleState (i == 1, dontSendNotification);
}

void KMVocalPushEditor::Content::toggleTheme()
{
    darkFlag() = ! darkFlag();
    proc.setDarkMode (darkFlag());
    lnf.applyTheme();
    if (auto* top = getParentComponent()) top->sendLookAndFeelChange();
    repaint();
}

void KMVocalPushEditor::Content::paint (Graphics& g)
{
    const auto& t = th();
    g.fillAll (t.bg);
    g.setGradientFill (ColourGradient (col::orange.withAlpha (darkFlag() ? 0.07f : 0.05f), (float) getWidth() * 0.5f, 0,
                                       Colours::transparentBlack, (float) getWidth() * 0.5f, 360, true));
    g.fillRect (getLocalBounds());

    // Header
    if (logo.isValid())
        g.drawImage (logo, Rectangle<float> (18, 6, 104, 52), RectanglePlacement::xLeft | RectanglePlacement::yMid);
    GlyphArrangement ga; ga.addLineOfText (font (24.0f), "VOCAL PUSH", 0, 0);
    Path title; ga.createPath (title);
    auto tb = title.getBounds();
    title.applyTransform (AffineTransform::translation (136 - tb.getX(), 28 - tb.getCentreY()));
    tb = title.getBounds();
    g.setGradientFill (ColourGradient (col::gold, tb.getX(), 0, col::red, tb.getRight(), 0, false));
    g.fillPath (title);
    g.setColour (t.dim); g.setFont (font (9.0f));
    g.drawText (String::fromUTF8 ("\xe2\x98\x86 MAXIMUM QUALITY \xe2\x98\x86"), Rectangle<float> (tb.getX(), tb.getBottom() + 4, tb.getWidth(), 11), Justification::centred);

    // Footer
    g.setColour (t.dim.withAlpha (0.8f)); g.setFont (font (9.5f, false));
    g.drawText ("kiesemusic.de", getLocalBounds().removeFromBottom (24).reduced (18, 0), Justification::centredRight);
    const int lat = proc.meters.latencyMs.load();
    g.drawText ("KieseMusic Vocal Push v3.0   |   Latency " + String (lat) + " ms", getLocalBounds().removeFromBottom (24).reduced (18, 0), Justification::centredLeft);
}

void KMVocalPushEditor::Content::resized()
{
    chain.setBounds (getLocalBounds());
    creative.setBounds (getLocalBounds());

    auto bar = Rectangle<int> (getWidth() / 2 - 200, 16, 400, 28);
    prev.setBounds (bar.removeFromLeft (30));
    save.setBounds (bar.removeFromRight (58)); bar.removeFromRight (6);
    next.setBounds (bar.removeFromRight (30));
    presetBox.setBounds (bar.reduced (6, 0));

    themeBtn.setBounds (getWidth() - 46, 16, 28, 28);
    pageCreative.setBounds (getWidth() - 160, 16, 104, 28);
    pageChain.setBounds (getWidth() - 278, 16, 112, 28);
}

void KMVocalPushEditor::Content::tick()
{
    phase += 1.0f;
    if (chain.isVisible()) chain.tick (phase);
    if (creative.isVisible()) creative.tick (phase);
    repaint (0, getHeight() - 24, getWidth(), 24);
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
        presetBox.addSectionHeading ("USER");
        for (int i = 0; i < userFiles.size(); ++i) presetBox.addItem (userFiles[i].getFileNameWithoutExtension(), 1000 + i);
    }
    presetBox.setText ("PRESETS", dontSendNotification);
}

void KMVocalPushEditor::Content::presetChosen()
{
    const int id = presetBox.getSelectedId();
    if (id >= 1000) proc.loadUserPreset (userFiles[id - 1000]);
    else if (id >= 1) proc.setCurrentProgram (id - 1);
}

void KMVocalPushEditor::Content::stepPreset (int d)
{
    const int n = presetBox.getNumItems();
    if (n == 0) return;
    const int idx = presetBox.getSelectedItemIndex();
    presetBox.setSelectedItemIndex (idx < 0 ? 0 : (idx + d + n) % n, sendNotificationSync);
}

void KMVocalPushEditor::Content::savePreset()
{
    chooser = std::make_unique<FileChooser> ("Preset speichern", KMVocalPushProcessor::userPresetFolder().getChildFile ("Mein Preset.kmpreset"), "*.kmpreset");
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
    : AudioProcessorEditor (&p), content (p, lnf)
{
    darkFlag() = p.isDarkMode();
    lnf.applyTheme();
    setLookAndFeel (&lnf);
    addAndMakeVisible (content);
    content.setSize (W, H);
    setResizable (true, true);
    setResizeLimits (W / 2, H / 2, W * 3 / 2, H * 3 / 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) W / H);
    setSize (W * 85 / 100, H * 85 / 100);
    startTimerHz (30);
}

KMVocalPushEditor::~KMVocalPushEditor() { stopTimer(); setLookAndFeel (nullptr); }

void KMVocalPushEditor::resized()
{
    content.setTransform (AffineTransform::scale ((float) getWidth() / W, (float) getHeight() / H));
}

void KMVocalPushEditor::timerCallback() { content.tick(); }
