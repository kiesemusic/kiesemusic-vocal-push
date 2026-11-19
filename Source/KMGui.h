// KieseMusic Vocal Push – GUI-Bausteine: Farben, LookAndFeel (3D-Knobs), Widgets, Mini-Visualisierungen
#pragma once
#include <JuceHeader.h>

namespace kmui
{
using namespace juce;

//==============================================================================
// KieseMusic-Farben (aus dem Logo)
namespace col
{
    const Colour bg      { 0xff101013 };
    const Colour panel   { 0xff18181d };
    const Colour panel2  { 0xff202027 };
    const Colour edge    { 0xff2c2c35 };
    const Colour gold    { 0xffffb435 };
    const Colour orange  { 0xffea7321 };
    const Colour red     { 0xffc40c0c };
    const Colour text    { 0xfff2f2f2 };
    const Colour dim     { 0xff8a8a94 };
}

inline Font font (float h, bool bold = true) { return Font (FontOptions (h, bold ? Font::bold : Font::plain)); }

// Verlauf Gold -> Orange -> Rot (t = 0..1)
inline Colour brand (float t)
{
    t = jlimit (0.0f, 1.0f, t);
    return t < 0.5f ? col::gold.interpolatedWith (col::orange, t * 2.0f)
                    : col::orange.interpolatedWith (col::red, (t - 0.5f) * 2.0f);
}

inline void fillPanel (Graphics& g, Rectangle<float> r, float radius = 10.0f)
{
    g.setGradientFill (ColourGradient (col::panel2, r.getX(), r.getY(), col::panel, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);
    g.setColour (Colours::white.withAlpha (0.05f));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    g.setColour (Colours::black.withAlpha (0.5f));
    g.drawRoundedRectangle (r.expanded (0.5f), radius, 1.0f);
}

inline void sectionTitle (Graphics& g, Rectangle<float> r, const String& t)
{
    g.setColour (col::dim);
    g.setFont (font (11.0f));
    g.drawText (t, r, Justification::centredLeft);
}

//==============================================================================
class LookAndFeel : public LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColour (Slider::textBoxTextColourId,       col::text);
        setColour (Slider::textBoxOutlineColourId,    Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId,  col::orange.withAlpha (0.4f));
        setColour (Label::textColourId,               col::text);
        setColour (ComboBox::backgroundColourId,      col::panel2);
        setColour (ComboBox::outlineColourId,         col::edge);
        setColour (ComboBox::textColourId,            col::text);
        setColour (ComboBox::arrowColourId,           col::gold);
        setColour (PopupMenu::backgroundColourId,     col::panel);
        setColour (PopupMenu::textColourId,           col::text);
        setColour (PopupMenu::headerTextColourId,     col::gold);
        setColour (PopupMenu::highlightedBackgroundColourId, col::orange);
        setColour (PopupMenu::highlightedTextColourId,       Colours::black);
        setColour (TextButton::textColourOffId,       col::text);
        setColour (TextButton::textColourOnId,        Colours::black);
        setColour (TextEditor::backgroundColourId,    col::panel2);
        setColour (TextEditor::textColourId,          col::text);
    }

    // 3D-Knob: Schatten, Bevel, Glanzlicht, Verlaufsring Gold->Rot
    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                           float a0, float a1, Slider& s) override
    {
        auto b = Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
        const float R = jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const float ringW = jmax (3.0f, R * 0.10f);
        const float ringR = R - ringW * 0.5f;
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;

        // Bahn (eingelassen)
        Path track; track.addCentredArc (c.x, c.y, ringR, ringR, 0, a0, a1, true);
        g.setColour (Colours::black.withAlpha (0.55f));
        g.strokePath (track, PathStrokeType (ringW + 2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (col::edge);
        g.strokePath (track, PathStrokeType (ringW, PathStrokeType::curved, PathStrokeType::rounded));

        // Wertebogen als Farbverlauf in Segmenten + Glow
        const float from = bipolar ? (a0 + a1) * 0.5f : a0;
        const float lo = jmin (from, ang), hi = jmax (from, ang);
        const int segs = jmax (1, (int) ((hi - lo) / 0.06f));
        for (int i = 0; i < segs; ++i)
        {
            const float s0 = lo + (hi - lo) * i / segs, s1 = lo + (hi - lo) * (i + 1) / segs;
            const float t = (s1 - a0) / (a1 - a0);
            Path seg; seg.addCentredArc (c.x, c.y, ringR, ringR, 0, s0, s1 + 0.01f, true);
            g.setColour (brand (t).withAlpha (0.22f));
            g.strokePath (seg, PathStrokeType (ringW * 2.4f, PathStrokeType::curved, PathStrokeType::butt));
            g.setColour (brand (t));
            g.strokePath (seg, PathStrokeType (ringW, PathStrokeType::curved, PathStrokeType::butt));
        }

        // Knopf-Körper
        const float kr = R - ringW * 2.2f;
        auto kb = Rectangle<float> (kr * 2, kr * 2).withCentre (c);
        Path body; body.addEllipse (kb);
        DropShadow (Colours::black.withAlpha (0.8f), (int) (kr * 0.35f), { 0, (int) (kr * 0.12f) }).drawForPath (g, body);

        ColourGradient bevel (Colour (0xff4a4a54), kb.getX(), kb.getY(), Colour (0xff0b0b0e), kb.getRight(), kb.getBottom(), false);
        g.setGradientFill (bevel); g.fillEllipse (kb);

        auto face = kb.reduced (kr * 0.10f);
        ColourGradient fg (Colour (0xff34343d), face.getCentreX(), face.getY(), Colour (0xff17171c), face.getCentreX(), face.getBottom(), false);
        g.setGradientFill (fg); g.fillEllipse (face);

        // feine Rillen
        g.setColour (Colours::white.withAlpha (0.035f));
        for (int i = 0; i < 36; ++i)
        {
            const float a = i * MathConstants<float>::twoPi / 36.0f;
            g.drawLine (c.x + std::sin (a) * face.getWidth() * 0.38f, c.y - std::cos (a) * face.getWidth() * 0.38f,
                        c.x + std::sin (a) * face.getWidth() * 0.48f, c.y - std::cos (a) * face.getWidth() * 0.48f, 1.0f);
        }

        // Glanzlicht oben
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.16f), face.getCentreX(), face.getY(),
                                           Colours::transparentWhite, face.getCentreX(), face.getCentreY(), false));
        g.fillEllipse (face.withHeight (face.getHeight() * 0.55f).reduced (face.getWidth() * 0.08f, 0));

        // Zeiger mit Glow
        const float pi0 = face.getWidth() * 0.12f, pi1 = face.getWidth() * 0.44f;
        const Point<float> p0 (c.x + std::sin (ang) * pi0, c.y - std::cos (ang) * pi0);
        const Point<float> p1 (c.x + std::sin (ang) * pi1, c.y - std::cos (ang) * pi1);
        const Colour ic = brand (pos);
        g.setColour (ic.withAlpha (0.35f)); g.drawLine ({ p0, p1 }, jmax (4.0f, kr * 0.16f));
        g.setColour (ic.brighter (0.4f));   g.drawLine ({ p0, p1 }, jmax (2.0f, kr * 0.07f));
    }

    void drawToggleButton (Graphics& g, ToggleButton& b, bool hi, bool) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        const bool on = b.getToggleState();
        if (on)
        {
            g.setGradientFill (ColourGradient (col::gold, r.getX(), r.getY(), col::orange, r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, r.getHeight() * 0.3f);
        }
        else
        {
            g.setColour (col::panel2); g.fillRoundedRectangle (r, r.getHeight() * 0.3f);
        }
        g.setColour (on ? col::gold.brighter (0.3f) : (hi ? col::orange : col::edge));
        g.drawRoundedRectangle (r, r.getHeight() * 0.3f, 1.2f);
        g.setColour (on ? Colours::black : col::text);
        g.setFont (font (jmin (13.0f, r.getHeight() * 0.5f)));
        g.drawText (b.getButtonText(), r, Justification::centred);
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool hi, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = b.getToggleState();
        g.setColour (down || on ? col::orange : col::panel2);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (hi ? col::gold : col::edge);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }

    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& cb) override
    {
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (col::panel2); g.fillRoundedRectangle (r, 5.0f);
        g.setColour (cb.hasKeyboardFocus (false) ? col::orange : col::edge); g.drawRoundedRectangle (r, 5.0f, 1.0f);
        Path arrow; const float ax = (float) w - 14.0f, ay = h * 0.5f;
        arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
        g.setColour (cb.isEnabled() ? col::gold : col::dim); g.fillPath (arrow);
    }
    Font getComboBoxFont (ComboBox&) override { return font (13.0f); }
    Font getPopupMenuFont() override { return font (14.0f, false); }
    void positionComboBoxText (ComboBox& cb, Label& l) override
    {
        l.setBounds (6, 1, cb.getWidth() - 26, cb.getHeight() - 2);
        l.setFont (getComboBoxFont (cb));
        l.setJustificationType (Justification::centredLeft);
    }
    Label* createSliderTextBox (Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (font (12.0f, false));
        l->setColour (Label::textColourId, col::dim);
        return l;
    }
};

//==============================================================================
// Knob mit Titel und Wertanzeige
class Knob : public Component
{
public:
    Knob (AudioProcessorValueTreeState& s, const String& paramId, const String& title, float titleSize = 13.0f)
    {
        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (Slider::TextBoxBelow, false, 100, 18);
        slider.setRotaryParameters (MathConstants<float>::pi * 1.22f, MathConstants<float>::pi * 2.78f, true);
        slider.setDoubleClickReturnValue (true, (double) s.getParameter (paramId)->convertFrom0to1 (s.getParameter (paramId)->getDefaultValue()));
        addAndMakeVisible (slider);
        att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, paramId, slider);
        label.setText (title, dontSendNotification);
        label.setJustificationType (Justification::centred);
        label.setFont (font (titleSize));
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
        titleH = (int) (titleSize + 6);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (titleH));
        slider.setBounds (r);
    }
    void setTooltip (const String& t) { slider.setTooltip (t); }
    Slider slider;
private:
    Label label;
    int titleH = 18;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
};

//==============================================================================
// Pill-Toggle an einen Bool-Parameter gebunden
class Toggle : public ToggleButton
{
public:
    Toggle (AudioProcessorValueTreeState& s, const String& paramId, const String& text) : ToggleButton (text)
    {
        att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (s, paramId, *this);
    }
private:
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> att;
};

//==============================================================================
// Dropdown an einen Choice-Parameter gebunden
class Choice : public ComboBox
{
public:
    Choice (AudioProcessorValueTreeState& s, const String& paramId, const StringArray& items)
    {
        addItemList (items, 1);
        att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (s, paramId, *this);
    }
private:
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

//==============================================================================
// Segment-Schalter (Buttons nebeneinander) für Choice-Parameter
// offset: erster Button entspricht Index 'offset'; allowOff: erneuter Klick -> Index 0
class Segments : public Component
{
public:
    Segments (AudioProcessorValueTreeState& s, const String& paramId, const StringArray& labels, int offsetIndex, bool allowOffClick)
        : names (labels), offset (offsetIndex), allowOff (allowOffClick)
    {
        auto* p = s.getParameter (paramId);
        att = std::make_unique<ParameterAttachment> (*p, [this] (float v) { current = roundToInt (v); repaint(); }, nullptr);
        att->sendInitialUpdate();
    }

    void paint (Graphics& g) override
    {
        const int n = names.size();
        const float w = (float) getWidth() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            auto r = Rectangle<float> (i * w, 0, w, (float) getHeight()).reduced (2.0f, 1.0f);
            const bool on = (i + offset) == current;
            if (on)
            {
                g.setGradientFill (ColourGradient (brand ((float) i / jmax (1, n - 1)), r.getX(), r.getY(),
                                                   brand ((float) i / jmax (1, n - 1)).darker (0.4f), r.getX(), r.getBottom(), false));
                g.fillRoundedRectangle (r, 5.0f);
            }
            else
            {
                g.setColour (col::panel2); g.fillRoundedRectangle (r, 5.0f);
                g.setColour (i == hover ? col::orange : col::edge); g.drawRoundedRectangle (r, 5.0f, 1.0f);
            }
            g.setColour (on ? Colours::black : col::text);
            g.setFont (font (jmin (12.0f, r.getHeight() * 0.42f)));
            g.drawFittedText (names[i], r.toNearestInt(), Justification::centred, 1, 0.7f);
        }
    }
    void mouseMove (const MouseEvent& e) override { hover = indexAt (e.x); repaint(); }
    void mouseExit (const MouseEvent&) override   { hover = -1; repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        const int idx = indexAt (e.x) + offset;
        const int value = (allowOff && idx == current) ? 0 : idx;
        att->setValueAsCompleteGesture ((float) value);
    }
    int value() const { return current; }

private:
    int indexAt (int x) const { return jlimit (0, names.size() - 1, (int) (x / ((float) getWidth() / names.size()))); }
    StringArray names;
    int offset = 0, current = 0, hover = -1;
    bool allowOff = false;
    std::unique_ptr<ParameterAttachment> att;
};

//==============================================================================
// Großes GR-Meter: Downward (nach unten, Gold->Rot) + Upward (nach oben, Gold)
class GainReductionMeter : public Component
{
public:
    void setValues (float downDb, float upDb, float limitDb)
    {
        down = down * 0.55f + downDb * 0.45f; up = up * 0.7f + upDb * 0.3f; lim = limitDb;
        hold = jmax (down, hold - 0.3f);
        repaint();
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (col::dim); g.setFont (font (11.0f));
        g.drawText ("GAIN REDUCTION", r.removeFromTop (16), Justification::centred);
        auto txt = r.removeFromBottom (36);

        auto bar = r.reduced (r.getWidth() * 0.30f, 4.0f).withTrimmedLeft (-6);
        g.setColour (Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (bar.expanded (2), 6.0f);
        g.setColour (col::panel2); g.fillRoundedRectangle (bar, 5.0f);

        // Null-Linie bei 25 % Höhe: oben Upward (bis +20 dB), unten Downward (bis -40 dB)
        const float zeroY = bar.getY() + bar.getHeight() * 0.25f;
        const float upPx = bar.getHeight() * 0.25f / 20.0f, dnPx = bar.getHeight() * 0.75f / 40.0f;

        g.setFont (font (9.0f, false));
        for (float d : { -10.f, -20.f, -30.f, -40.f, 10.f, 20.f, 0.f })
        {
            const float yy = d >= 0 ? zeroY - d * upPx : zeroY - d * dnPx;
            g.setColour (d == 0 ? col::dim : col::edge);
            g.drawHorizontalLine ((int) yy, bar.getX(), bar.getRight());
            g.setColour (col::dim);
            g.drawText ((d > 0 ? "+" : "") + String ((int) d), Rectangle<float> (bar.getRight() + 3, yy - 6, 26, 12), Justification::left);
        }

        if (up > 0.05f)
        {
            auto ub = Rectangle<float> (bar.getX() + 3, zeroY - jmin (20.0f, up) * upPx, bar.getWidth() - 6, jmin (20.0f, up) * upPx);
            g.setGradientFill (ColourGradient (col::gold.brighter (0.3f), ub.getX(), ub.getY(), col::gold.darker (0.3f), ub.getX(), ub.getBottom(), false));
            g.fillRoundedRectangle (ub, 3.0f);
        }
        if (down > 0.05f)
        {
            auto db = Rectangle<float> (bar.getX() + 3, zeroY, bar.getWidth() - 6, jmin (40.0f, down) * dnPx);
            ColourGradient gr (col::gold, 0, zeroY, col::red, 0, zeroY + 40.0f * dnPx, false);
            gr.addColour (0.4, col::orange);
            g.setGradientFill (gr); g.fillRoundedRectangle (db, 3.0f);
        }
        const float hy = zeroY + jmin (40.0f, hold) * dnPx;
        g.setColour (col::text); g.fillRect (bar.getX() + 2, hy - 1, bar.getWidth() - 4, 2.0f);

        g.setColour (col::text); g.setFont (font (16.0f));
        g.drawText ("-" + String (down, 1), txt.removeFromTop (20), Justification::centred);
        g.setColour (col::gold); g.setFont (font (11.0f, false));
        g.drawText ("UP +" + String (up, 1) + (lim > 0.1f ? "   LIM " + String (lim, 1) : String()), txt, Justification::centred);
    }
private:
    float down = 0, up = 0, hold = 0, lim = 0;
};

// Kleiner horizontaler Balken (z. B. De-Esser-Arbeit, Ducking)
class MiniBar : public Component
{
public:
    MiniBar (const String& t, float maxValue) : title (t), maxV (maxValue) {}
    void setValue (float v) { value = value * 0.6f + v * 0.4f; repaint(); }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (col::dim); g.setFont (font (10.0f));
        g.drawText (title, r.removeFromLeft (r.getWidth() * 0.32f), Justification::centredLeft);
        auto bar = r.reduced (0, r.getHeight() * 0.3f);
        g.setColour (col::panel2); g.fillRoundedRectangle (bar, 3.0f);
        const float t = jlimit (0.0f, 1.0f, value / maxV);
        g.setGradientFill (ColourGradient (col::gold, bar.getX(), 0, col::red, bar.getRight(), 0, false));
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * t), 3.0f);
    }
private:
    String title; float maxV = 1, value = 0;
};

// De-Harsh: 24-Band-Anzeige der aktuellen Resonanz-Absenkungen
class HarshDisplay : public Component
{
public:
    void setCuts (const float* c, int n) { for (int i = 0; i < jmin (n, 24); ++i) cuts[(size_t) i] = cuts[(size_t) i] * 0.5f + c[i] * 0.5f; repaint(); }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r, 6.0f);
        auto labels = r.removeFromBottom (13);
        auto area = r.reduced (6, 5);
        const float w = area.getWidth() / 24.0f;
        for (int i = 0; i < 24; ++i)
        {
            const float t = jlimit (0.0f, 1.0f, cuts[(size_t) i] / 12.0f);
            auto b = Rectangle<float> (area.getX() + i * w + 1, area.getY(), w - 2, area.getHeight() * t);
            g.setColour (col::edge); g.fillRect (area.getX() + i * w + 1, area.getY(), w - 2, 1.5f);
            if (t > 0.01f) { g.setColour (brand (0.3f + 0.7f * t)); g.fillRoundedRectangle (b, 1.5f); }
        }
        g.setColour (col::dim); g.setFont (font (9.0f, false));
        g.drawText ("1.2k", labels.withTrimmedLeft (6), Justification::centredLeft);
        g.drawText ("4k", labels, Justification::centred);
        g.drawText ("14k", labels.withTrimmedRight (6), Justification::centredRight);
    }
private:
    std::array<float, 24> cuts {};
};

// Delay: animierte Echo-Taps (Abstand = Notenwert, Höhe = Feedback)
class DelayDisplay : public Component
{
public:
    void setState (bool isOn, float fb, float level, float duck) { on = isOn; feedback = fb; lvl = lvl * 0.7f + level * 0.3f; duckDb = duck; phase += 0.04f; repaint(); }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r, 6.0f);
        auto a = r.reduced (8, 6);
        const int taps = 7;
        for (int i = 0; i < taps; ++i)
        {
            const float amp = std::pow (jmax (0.05f, feedback * 0.9f), (float) i) * (on ? 1.0f : 0.25f);
            const float x = a.getX() + a.getWidth() * (i + 0.5f) / taps;
            const float h = a.getHeight() * amp * (0.75f + 0.25f * jlimit (0.0f, 1.0f, lvl * 20.0f));
            g.setColour (brand ((float) i / taps).withAlpha (on ? 0.95f : 0.3f));
            g.fillRoundedRectangle (x - 3, a.getBottom() - h, 6, h, 2.0f);
        }
        if (on && duckDb > 0.5f)
        {
            g.setColour (col::text.withAlpha (0.7f)); g.setFont (font (9.0f, false));
            g.drawText ("DUCK -" + String (duckDb, 0) + " dB", r.reduced (6, 3), Justification::topRight);
        }
    }
private:
    bool on = false; float feedback = 0, lvl = 0, duckDb = 0, phase = 0;
};

// Reverb: Abklingkurve, Breite = Size, Füllung = aktueller Pegel
class ReverbDisplay : public Component
{
public:
    void setState (bool isOn, float size, float level, float duck) { on = isOn; sz = size; lvl = lvl * 0.7f + level * 0.3f; duckDb = duck; repaint(); }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r, 6.0f);
        auto a = r.reduced (8, 6);
        Path p; p.startNewSubPath (a.getX(), a.getBottom());
        const float len = 0.35f + 0.65f * sz;
        for (int i = 0; i <= 60; ++i)
        {
            const float t = i / 60.0f;
            const float y = std::exp (-t / (0.18f * len)) * (0.6f + 0.4f * jlimit (0.0f, 1.0f, lvl * 30.0f));
            p.lineTo (a.getX() + t * a.getWidth(), a.getBottom() - y * a.getHeight());
        }
        p.lineTo (a.getRight(), a.getBottom()); p.closeSubPath();
        g.setGradientFill (ColourGradient (col::gold.withAlpha (on ? 0.85f : 0.2f), a.getX(), a.getY(),
                                           col::red.withAlpha (on ? 0.15f : 0.05f), a.getRight(), a.getBottom(), false));
        g.fillPath (p);
        if (on && duckDb > 0.5f)
        {
            g.setColour (col::text.withAlpha (0.7f)); g.setFont (font (9.0f, false));
            g.drawText ("DUCK -" + String (duckDb, 0) + " dB", r.reduced (6, 3), Justification::topRight);
        }
    }
private:
    bool on = false; float sz = 0.5f, lvl = 0, duckDb = 0;
};

// Kleiner Pegelmesser IN/OUT
class LevelMeter : public Component
{
public:
    explicit LevelMeter (const String& t) : title (t) {}
    void setPeak (float lin) { const float db = Decibels::gainToDecibels (lin, -60.0f); level = jmax (db, level - 1.2f); repaint(); }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (col::dim); g.setFont (font (9.0f));
        g.drawText (title, r.removeFromBottom (12), Justification::centred);
        auto bar = r.reduced (r.getWidth() * 0.3f, 0);
        g.setColour (col::panel2); g.fillRoundedRectangle (bar, 2.0f);
        const float t = jlimit (0.0f, 1.0f, (level + 60.0f) / 60.0f);
        auto f = bar.withTop (bar.getBottom() - bar.getHeight() * t);
        g.setGradientFill (ColourGradient (col::red, 0, bar.getY(), col::gold, 0, bar.getBottom(), false));
        g.fillRoundedRectangle (f, 2.0f);
    }
private:
    String title; float level = -60;
};

} // namespace kmui
