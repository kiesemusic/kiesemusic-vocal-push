// KieseMusic Vocal Push – GUI-Bausteine v3: Light/Dark-Theme, Karten, 3D-Knobs, Fader, Screens
#pragma once
#include <JuceHeader.h>

namespace kmui
{
using namespace juce;

//==============================================================================
// Theme
struct Theme
{
    Colour bg, card, cardHi, shadow, highlight, text, dim, faceTop, faceBottom, edge, track, well;
};

inline const Theme& darkTheme()
{
    static const Theme t { Colour (0xff111114), Colour (0xff1c1c21), Colour (0xff25252c), Colours::black.withAlpha (0.65f), Colours::white.withAlpha (0.03f),
                           Colour (0xfff2f2f2), Colour (0xff8a8a94), Colour (0xff3a3a43), Colour (0xff15151a), Colour (0xff2c2c35), Colour (0xff2a2a31), Colour (0xff141418) };
    return t;
}
inline const Theme& lightTheme()
{
    static const Theme t { Colour (0xffe4e5e9), Colour (0xfff1f2f5), Colour (0xfffafbfc), Colours::black.withAlpha (0.16f), Colours::white.withAlpha (0.9f),
                           Colour (0xff2a2a30), Colour (0xff8c8d96), Colour (0xfffdfdfe), Colour (0xffd9dadf), Colour (0xffcfd0d6), Colour (0xffd3d4da), Colour (0xffe9eaee) };
    return t;
}
inline bool& darkFlag() { static bool d = true; return d; }
inline const Theme& th() { return darkFlag() ? darkTheme() : lightTheme(); }

// Markenfarben (aus dem Logo)
namespace col
{
    const Colour gold    { 0xffffb435 };
    const Colour orange  { 0xffea7321 };
    const Colour red     { 0xffc40c0c };
    const Colour screen  { 0xff101013 };
    const Colour screen2 { 0xff1c1c22 };
    const Colour sText   { 0xffeeeeee };
    const Colour sDim    { 0xff7c7c86 };
}

inline Font font (float h, bool bold = true) { return Font (FontOptions (h, bold ? Font::bold : Font::plain)); }

inline Colour brand (float t)
{
    t = jlimit (0.0f, 1.0f, t);
    return t < 0.5f ? col::gold.interpolatedWith (col::orange, t * 2.0f) : col::orange.interpolatedWith (col::red, (t - 0.5f) * 2.0f);
}

// Erhabene Karte
inline void drawCard (Graphics& g, Rectangle<float> r, float radius = 14.0f)
{
    const auto& t = th();
    Path p; p.addRoundedRectangle (r, radius);
    DropShadow (t.shadow, 22, { 6, 9 }).drawForPath (g, p);
    if (! darkFlag()) DropShadow (t.highlight, 16, { -5, -6 }).drawForPath (g, p);
    g.setGradientFill (ColourGradient (t.cardHi, r.getX(), r.getY(), t.card, r.getX(), r.getY() + r.getHeight() * 0.35f, false));
    g.fillPath (p);
    g.setColour (darkFlag() ? Colours::white.withAlpha (0.06f) : Colours::white.withAlpha (0.8f));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

// Eingelassene Mulde
inline void drawWell (Graphics& g, Rectangle<float> r, float radius)
{
    const auto& t = th();
    g.setColour (t.well); g.fillRoundedRectangle (r, radius);
    g.setGradientFill (ColourGradient (Colours::black.withAlpha (darkFlag() ? 0.45f : 0.10f), r.getX(), r.getY(),
                                       Colours::transparentBlack, r.getX(), r.getY() + 24, false));
    g.fillRoundedRectangle (r, radius);
    g.setColour (darkFlag() ? Colours::white.withAlpha (0.04f) : Colours::white.withAlpha (0.9f));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

// Dunkler Glas-Screen (in beiden Modi dunkel)
inline void drawScreen (Graphics& g, Rectangle<float> r, float radius = 10.0f)
{
    Path p; p.addRoundedRectangle (r, radius);
    DropShadow (Colours::black.withAlpha (darkFlag() ? 0.6f : 0.25f), 10, { 0, 3 }).drawForPath (g, p);
    g.setGradientFill (ColourGradient (col::screen2, r.getX(), r.getY(), col::screen, r.getX(), r.getBottom(), false));
    g.fillPath (p);
    g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.07f), r.getCentreX(), r.getY(), Colours::transparentWhite, r.getCentreX(), r.getY() + r.getHeight() * 0.5f, false));
    g.fillRoundedRectangle (r.reduced (2).withHeight (r.getHeight() * 0.45f), radius);
    g.setColour (Colours::white.withAlpha (0.07f)); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

inline void drawPowerIcon (Graphics& g, Rectangle<float> r, bool on)
{
    const auto c = r.getCentre(); const float rad = r.getWidth() * 0.28f;
    Path arc; arc.addCentredArc (c.x, c.y, rad, rad, 0, 0.75f, MathConstants<float>::twoPi - 0.75f, true);
    g.setColour (on ? col::orange : th().dim);
    g.strokePath (arc, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
    g.drawLine (c.x, c.y - rad - 1.5f, c.x, c.y - rad * 0.15f, 1.8f);
}

//==============================================================================
class LookAndFeel : public LookAndFeel_V4
{
public:
    LookAndFeel() { applyTheme(); }

    void applyTheme()
    {
        const auto& t = th();
        setColour (Slider::textBoxTextColourId, t.dim);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId, col::orange.withAlpha (0.4f));
        setColour (Label::textColourId, t.text);
        setColour (ComboBox::backgroundColourId, t.card);
        setColour (ComboBox::outlineColourId, t.edge);
        setColour (ComboBox::textColourId, t.text);
        setColour (ComboBox::arrowColourId, col::orange);
        setColour (PopupMenu::backgroundColourId, t.card);
        setColour (PopupMenu::textColourId, t.text);
        setColour (PopupMenu::headerTextColourId, col::orange);
        setColour (PopupMenu::highlightedBackgroundColourId, col::orange);
        setColour (PopupMenu::highlightedTextColourId, Colours::black);
        setColour (TextButton::textColourOffId, t.text);
        setColour (TextButton::textColourOnId, Colours::black);
        setColour (TooltipWindow::backgroundColourId, t.card);
        setColour (TooltipWindow::textColourId, t.text);
        setColour (TooltipWindow::outlineColourId, t.edge);
        setColour (TextEditor::backgroundColourId, t.card);
        setColour (TextEditor::textColourId, t.text);
    }

    // 3D-Knob: Körper mit Schatten, Skalenpunkte im Markenverlauf
    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override
    {
        const auto& t = th();
        auto b = Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
        const float R = jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const float ringW = jmax (2.5f, R * 0.075f);
        const float ringR = R - ringW;
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float mid = (a0 + a1) * 0.5f;

        const int dots = 31;
        for (int i = 0; i < dots; ++i)
        {
            const float a = a0 + (a1 - a0) * i / (dots - 1);
            const float rr = R - ringW * 0.2f;
            const bool lit = bipolar ? (a >= jmin (ang, mid) - 0.001f && a <= jmax (ang, mid) + 0.001f) : a <= ang + 0.001f;
            g.setColour (lit ? brand ((a - a0) / (a1 - a0)) : t.edge);
            const float ds = lit ? ringW * 0.62f : ringW * 0.42f;
            g.fillEllipse (c.x + std::sin (a) * rr - ds * 0.5f, c.y - std::cos (a) * rr - ds * 0.5f, ds, ds);
        }

        const float kr = ringR - ringW * 1.6f;
        auto kb = Rectangle<float> (kr * 2, kr * 2).withCentre (c);
        Path body; body.addEllipse (kb);
        DropShadow (t.shadow, (int) (kr * 0.45f), { (int) (kr * 0.08f), (int) (kr * 0.16f) }).drawForPath (g, body);
        if (! darkFlag()) DropShadow (t.highlight, (int) (kr * 0.35f), { -(int) (kr * 0.08f), -(int) (kr * 0.1f) }).drawForPath (g, body);

        g.setGradientFill (ColourGradient (t.faceTop, kb.getX(), kb.getY(), t.faceBottom, kb.getRight(), kb.getBottom(), false));
        g.fillEllipse (kb);
        auto face = kb.reduced (kr * 0.08f);
        g.setGradientFill (ColourGradient (t.faceTop.interpolatedWith (t.faceBottom, 0.25f), face.getCentreX(), face.getY(),
                                           t.faceBottom.interpolatedWith (t.faceTop, 0.15f), face.getCentreX(), face.getBottom(), false));
        g.fillEllipse (face);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (darkFlag() ? 0.12f : 0.7f), face.getCentreX(), face.getY(),
                                           Colours::transparentWhite, face.getCentreX(), face.getCentreY(), false));
        g.fillEllipse (face.withHeight (face.getHeight() * 0.5f).reduced (face.getWidth() * 0.1f, 0));

        const float p0 = face.getWidth() * 0.18f, p1 = face.getWidth() * 0.42f;
        const Point<float> a (c.x + std::sin (ang) * p0, c.y - std::cos (ang) * p0), e (c.x + std::sin (ang) * p1, c.y - std::cos (ang) * p1);
        const Colour ic = brand (pos);
        g.setColour (ic.withAlpha (0.3f)); g.drawLine ({ a, e }, jmax (4.0f, kr * 0.14f));
        g.setColour (ic); g.drawLine ({ a, e }, jmax (2.2f, kr * 0.065f));
    }

    // Vertikaler Fader
    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float minP, float maxP, Slider::SliderStyle style, Slider& s) override
    {
        if (style != Slider::LinearVertical) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minP, maxP, style, s); return; }
        const auto& t = th();
        auto r = Rectangle<int> (x, y, w, h).toFloat();
        const float cx = r.getCentreX();
        auto groove = Rectangle<float> (cx - 3.0f, r.getY(), 6.0f, r.getHeight());
        g.setColour (darkFlag() ? Colours::black.withAlpha (0.55f) : Colour (0xffc9cad0)); g.fillRoundedRectangle (groove, 3.0f);
        auto fill = groove.withTop (pos);
        g.setGradientFill (ColourGradient (col::red, 0, r.getY(), col::gold, 0, r.getBottom(), false));
        g.fillRoundedRectangle (fill.reduced (1.0f, 0), 2.0f);
        for (int i = 0; i <= 10; ++i)
        {
            const float yy = r.getY() + r.getHeight() * i / 10.0f;
            g.setColour (t.edge);
            g.fillRect (cx - 15.0f, yy, i % 5 == 0 ? 7.0f : 4.0f, 1.0f);
            g.fillRect (cx + 9.0f, yy, i % 5 == 0 ? 7.0f : 4.0f, 1.0f);
        }
        auto thumb = Rectangle<float> (28.0f, 12.0f).withCentre ({ cx, pos });
        Path tp; tp.addRoundedRectangle (thumb, 4.0f);
        DropShadow (t.shadow, 6, { 0, 2 }).drawForPath (g, tp);
        g.setGradientFill (ColourGradient (t.faceTop, 0, thumb.getY(), t.faceBottom, 0, thumb.getBottom(), false));
        g.fillPath (tp);
        g.setColour (brand (1.0f - (pos - r.getY()) / jmax (1.0f, r.getHeight())));
        g.fillRect (thumb.getX() + 5, thumb.getCentreY() - 1, thumb.getWidth() - 10, 2.0f);
    }

    void drawToggleButton (Graphics& g, ToggleButton& b, bool hi, bool) override
    {
        const auto& t = th();
        auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        const bool on = b.getToggleState();
        if (on) { g.setGradientFill (ColourGradient (col::gold, r.getX(), r.getY(), col::orange, r.getX(), r.getBottom(), false)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); }
        else    { g.setColour (t.well); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); }
        g.setColour (on ? col::gold.brighter (0.2f) : (hi ? col::orange : t.edge));
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
        g.setColour (on ? Colours::black : t.text);
        g.setFont (font (jmin (11.5f, r.getHeight() * 0.5f)));
        g.drawText (b.getButtonText(), r, Justification::centred);
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool hi, bool down) override
    {
        const auto& t = th();
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = b.getToggleState();
        g.setColour (down || on ? col::orange : t.well);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (hi ? col::orange : t.edge);
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
    }
    void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
    {
        g.setColour (b.getToggleState() ? Colours::black : th().text);
        g.setFont (font (11.5f));
        g.drawText (b.getButtonText(), b.getLocalBounds(), Justification::centred);
    }

    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& cb) override
    {
        const auto& t = th();
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (t.well); g.fillRoundedRectangle (r, h * 0.5f);
        g.setColour (cb.hasKeyboardFocus (false) ? col::orange : t.edge); g.drawRoundedRectangle (r, h * 0.5f, 1.0f);
        Path arrow; const float ax = (float) w - 14.0f, ay = h * 0.5f;
        arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
        g.setColour (cb.isEnabled() ? col::orange : t.dim); g.fillPath (arrow);
    }
    Font getComboBoxFont (ComboBox&) override { return font (12.0f); }
    Font getPopupMenuFont() override { return font (14.0f, false); }
    void positionComboBoxText (ComboBox& cb, Label& l) override
    {
        l.setBounds (10, 1, cb.getWidth() - 28, cb.getHeight() - 2);
        l.setFont (getComboBoxFont (cb));
        l.setJustificationType (Justification::centred);
    }
    Label* createSliderTextBox (Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (font (10.5f, false));
        l->setColour (Label::textColourId, th().dim);
        return l;
    }
};

//==============================================================================
// Knob mit Titel unten und Wertanzeige
class Knob : public Component
{
public:
    Knob (AudioProcessorValueTreeState& s, const String& paramId, const String& title, float titleSize = 11.0f, bool showValue = true)
        : name (title), tsize (titleSize)
    {
        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (showValue ? Slider::TextBoxBelow : Slider::NoTextBox, false, 90, 14);
        slider.setRotaryParameters (MathConstants<float>::pi * 1.22f, MathConstants<float>::pi * 2.78f, true);
        auto* p = s.getParameter (paramId);
        slider.setDoubleClickReturnValue (true, (double) p->convertFrom0to1 (p->getDefaultValue()));
        addAndMakeVisible (slider);
        att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, paramId, slider);
    }
    void setTooltip (const String& t) { slider.setTooltip (t); }
    void paint (Graphics& g) override
    {
        g.setColour (th().text.withAlpha (0.88f));
        g.setFont (font (tsize));
        g.drawText (name, getLocalBounds().removeFromBottom ((int) tsize + 4), Justification::centred);
    }
    void resized() override { slider.setBounds (getLocalBounds().withTrimmedBottom ((int) tsize + 3)); }
    Slider slider;
private:
    String name; float tsize;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
};

// Vertikaler Fader mit Wert-Pille oben und Titel unten
class Fader : public Component
{
public:
    Fader (AudioProcessorValueTreeState& s, const String& paramId, const String& title) : name (title)
    {
        slider.setSliderStyle (Slider::LinearVertical);
        slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        auto* p = s.getParameter (paramId);
        slider.setDoubleClickReturnValue (true, (double) p->convertFrom0to1 (p->getDefaultValue()));
        addAndMakeVisible (slider);
        att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, paramId, slider);
        slider.onValueChange = [this] { repaint(); };
    }
    void setTooltip (const String& t) { slider.setTooltip (t); }
    void paint (Graphics& g) override
    {
        const auto& t = th();
        auto r = getLocalBounds().toFloat();
        auto pill = r.removeFromTop (18).withSizeKeepingCentre (jmin (r.getWidth(), 54.0f), 16.0f);
        g.setColour (t.well); g.fillRoundedRectangle (pill, 8.0f);
        g.setColour (t.edge); g.drawRoundedRectangle (pill, 8.0f, 1.0f);
        g.setColour (t.text); g.setFont (font (10.0f));
        g.drawText (slider.getTextFromValue (slider.getValue()), pill, Justification::centred);
        g.setColour (t.text.withAlpha (0.88f)); g.setFont (font (10.0f));
        g.drawFittedText (name, r.removeFromBottom (26).toNearestInt(), Justification::centred, 2, 0.8f);
    }
    void resized() override { slider.setBounds (getLocalBounds().withTrimmedTop (24).withTrimmedBottom (28)); }
    Slider slider;
private:
    String name;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
};

// Runder Power-Schalter (Bool-Parameter)
class PowerButton : public Button
{
public:
    PowerButton (AudioProcessorValueTreeState& s, const String& paramId) : Button ("power")
    {
        setClickingTogglesState (true);
        att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (s, paramId, *this);
    }
    void paintButton (Graphics& g, bool hi, bool) override
    {
        const auto& t = th();
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (t.well); g.fillEllipse (r);
        g.setColour (hi ? col::orange : t.edge); g.drawEllipse (r, 1.0f);
        if (getToggleState()) { g.setColour (col::orange.withAlpha (0.16f)); g.fillEllipse (r.reduced (2)); }
        drawPowerIcon (g, r, getToggleState());
    }
private:
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> att;
};

class Toggle : public ToggleButton
{
public:
    Toggle (AudioProcessorValueTreeState& s, const String& paramId, const String& text) : ToggleButton (text)
    { att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (s, paramId, *this); }
private:
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> att;
};

class Choice : public ComboBox
{
public:
    Choice (AudioProcessorValueTreeState& s, const String& paramId, const StringArray& items)
    { addItemList (items, 1); att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (s, paramId, *this); }
private:
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

//==============================================================================
// Screen mit Typ-Karussell (< NAME >, Punkte) und eigener Live-Grafik
class CarouselScreen : public Component
{
public:
    std::function<void (Graphics&, Rectangle<float>, int)> drawVisual;

    CarouselScreen (AudioProcessorValueTreeState& s, const String& paramId, const StringArray& labels) : names (labels)
    {
        att = std::make_unique<ParameterAttachment> (*s.getParameter (paramId), [this] (float v) { current = roundToInt (v); repaint(); }, nullptr);
        att->sendInitialUpdate();
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        drawScreen (g, r);
        auto inner = r.reduced (24, 6);
        auto bottom = inner.removeFromBottom (24);
        if (drawVisual) { Graphics::ScopedSaveState ss (g); g.reduceClipRegion (inner.toNearestInt()); drawVisual (g, inner, current); }

        g.setColour (col::sText); g.setFont (font (11.0f));
        g.drawText (names[current], bottom.removeFromTop (14), Justification::centred);
        const int n = names.size();
        const float total = n * 6.0f + (n - 1) * 3.0f;
        float dx = bottom.getCentreX() - total * 0.5f;
        for (int i = 0; i < n; ++i, dx += 9.0f)
        {
            g.setColour (i == current ? col::orange : col::sDim.withAlpha (0.6f));
            const float d = i == current ? 6.0f : 4.0f;
            g.fillEllipse (dx + (6.0f - d) * 0.5f, bottom.getCentreY() - d * 0.5f, d, d);
        }
        g.setFont (font (16.0f));
        g.setColour (hoverSide < 0 ? col::orange : col::sDim);
        g.drawText ("<", r.withWidth (24).withTrimmedBottom (20), Justification::centred);
        g.setColour (hoverSide > 0 ? col::orange : col::sDim);
        g.drawText (">", r.withLeft (r.getRight() - 24).withTrimmedBottom (20), Justification::centred);
    }
    void mouseMove (const MouseEvent& e) override { const int s = side (e.x); if (s != hoverSide) { hoverSide = s; repaint(); } }
    void mouseExit (const MouseEvent&) override   { hoverSide = 0; repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        const int s = side (e.x);
        if (s == 0) return;
        const int n = names.size();
        att->setValueAsCompleteGesture ((float) ((current + s + n) % n));
    }
    int index() const { return current; }
private:
    int side (int x) const { return x < 30 ? -1 : (x > getWidth() - 30 ? 1 : 0); }
    StringArray names; int current = 0, hoverSide = 0;
    std::unique_ptr<ParameterAttachment> att;
};

// Screen mit Titel und Live-Grafik
class VisualScreen : public Component
{
public:
    explicit VisualScreen (const String& t) : title (t) {}
    std::function<void (Graphics&, Rectangle<float>)> drawVisual;
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        drawScreen (g, r);
        auto inner = r.reduced (8, 6);
        auto label = inner.removeFromBottom (14);
        if (drawVisual) { Graphics::ScopedSaveState ss (g); g.reduceClipRegion (inner.toNearestInt()); drawVisual (g, inner); }
        g.setColour (col::sText); g.setFont (font (10.5f));
        g.drawText (title, label, Justification::centred);
    }
private:
    String title;
};

// Segment-Schalter
class Segments : public Component
{
public:
    Segments (AudioProcessorValueTreeState& s, const String& paramId, const StringArray& labels) : names (labels)
    {
        att = std::make_unique<ParameterAttachment> (*s.getParameter (paramId), [this] (float v) { current = roundToInt (v); repaint(); }, nullptr);
        att->sendInitialUpdate();
    }
    void paint (Graphics& g) override
    {
        const auto& t = th();
        const float w = (float) getWidth() / (float) names.size();
        for (int i = 0; i < names.size(); ++i)
        {
            auto r = Rectangle<float> (i * w, 0, w, (float) getHeight()).reduced (2.0f, 1.0f);
            const bool on = i == current;
            if (on) { g.setGradientFill (ColourGradient (col::gold, r.getX(), r.getY(), col::orange, r.getX(), r.getBottom(), false)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); }
            else    { g.setColour (t.well); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); g.setColour (t.edge); g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f); }
            g.setColour (on ? Colours::black : t.text); g.setFont (font (11.0f));
            g.drawText (names[i], r, Justification::centred);
        }
    }
    void mouseUp (const MouseEvent& e) override
    {
        att->setValueAsCompleteGesture ((float) jlimit (0, names.size() - 1, (int) (e.x / ((float) getWidth() / (float) names.size()))));
    }
private:
    StringArray names; int current = 0;
    std::unique_ptr<ParameterAttachment> att;
};

//==============================================================================
// Hilfsfunktionen für Screen-Grafiken
inline void drawBar (Graphics& g, Rectangle<float> r, float t)
{
    g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setGradientFill (ColourGradient (col::gold, r.getX(), 0, col::red, r.getRight(), 0, false));
    g.fillRoundedRectangle (r.withWidth (r.getWidth() * jlimit (0.0f, 1.0f, t)), r.getHeight() * 0.5f);
}
inline void screenText (Graphics& g, Rectangle<float> r, const String& s, Justification j, float size = 9.5f, Colour c = col::sDim)
{
    g.setColour (c); g.setFont (font (size, false)); g.drawText (s, r, j);
}

// Glatte Kurve aus Werten (0..1)
inline Path smoothCurve (const float* v, int n, Rectangle<float> r, bool closed)
{
    Path p;
    auto pt = [&] (int i) { return Point<float> (r.getX() + r.getWidth() * i / (float) (n - 1), r.getBottom() - r.getHeight() * jlimit (0.0f, 1.0f, v[i])); };
    if (closed) { p.startNewSubPath (r.getX(), r.getBottom()); p.lineTo (pt (0)); }
    else p.startNewSubPath (pt (0));
    for (int i = 1; i < n; ++i)
    {
        const auto a = pt (i - 1), b = pt (i);
        const float mx = (a.x + b.x) * 0.5f;
        p.cubicTo (mx, a.y, mx, b.y, b.x, b.y);
    }
    if (closed) { p.lineTo (r.getRight(), r.getBottom()); p.closeSubPath(); }
    return p;
}

} // namespace kmui
