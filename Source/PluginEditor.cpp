#include "PluginEditor.h"

#if KM_HAS_LOGO
 #include "BinaryData.h"
#endif

using namespace juce;

static Font kmFont (float h, bool bold = true)
{
    return Font (FontOptions (h, bold ? Font::bold : Font::plain));
}

static const String kStar = String::fromUTF8 ("\xe2\x98\x86"); // ☆

//==============================================================================
KMLookAndFeel::KMLookAndFeel()
{
    setColour (Slider::textBoxTextColourId,       kmTheme::text);
    setColour (Slider::textBoxOutlineColourId,    Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Label::textColourId,               kmTheme::text);
    setColour (ComboBox::backgroundColourId,      kmTheme::panel);
    setColour (ComboBox::outlineColourId,         kmTheme::panelEdge);
    setColour (ComboBox::textColourId,            kmTheme::text);
    setColour (ComboBox::arrowColourId,           kmTheme::accent);
    setColour (PopupMenu::backgroundColourId,     kmTheme::panel);
    setColour (PopupMenu::textColourId,           kmTheme::text);
    setColour (PopupMenu::highlightedBackgroundColourId, kmTheme::accent);
    setColour (PopupMenu::highlightedTextColourId,       Colours::black);
    setColour (TextButton::textColourOffId,       kmTheme::text);
    setColour (TextButton::textColourOnId,        Colours::black);
}

void KMLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                      float startAngle, float endAngle, Slider&)
{
    auto bounds = Rectangle<int> (x, y, w, h).toFloat().reduced (6.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float arcW = jmax (3.0f, radius * 0.09f);

    // Bahn
    Path track;
    track.addCentredArc (centre.x, centre.y, radius - arcW, radius - arcW, 0.0f, startAngle, endAngle, true);
    g.setColour (kmTheme::panelEdge);
    g.strokePath (track, PathStrokeType (arcW, PathStrokeType::curved, PathStrokeType::rounded));

    // Wertebogen mit Glow
    Path value;
    value.addCentredArc (centre.x, centre.y, radius - arcW, radius - arcW, 0.0f, startAngle, angle, true);
    g.setColour (kmTheme::accent.withAlpha (0.25f));
    g.strokePath (value, PathStrokeType (arcW * 2.6f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour (kmTheme::accent);
    g.strokePath (value, PathStrokeType (arcW, PathStrokeType::curved, PathStrokeType::rounded));

    // Knopfkörper
    const float knobR = radius - arcW * 2.6f;
    ColourGradient grad (Colour (0xff34343c), centre.x, centre.y - knobR,
                         Colour (0xff101013), centre.x, centre.y + knobR, false);
    g.setGradientFill (grad);
    g.fillEllipse (centre.x - knobR, centre.y - knobR, knobR * 2, knobR * 2);
    g.setColour (Colours::black.withAlpha (0.6f));
    g.drawEllipse (centre.x - knobR, centre.y - knobR, knobR * 2, knobR * 2, 1.5f);

    // Zeiger
    Path pointer;
    const float pw = jmax (2.5f, knobR * 0.08f);
    pointer.addRoundedRectangle (-pw / 2, -knobR + knobR * 0.12f, pw, knobR * 0.42f, pw / 2);
    g.setColour (kmTheme::text);
    g.fillPath (pointer, AffineTransform::rotation (angle).translated (centre));
}

void KMLookAndFeel::drawToggleButton (Graphics& g, ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (2.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? kmTheme::accent : kmTheme::panel);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? kmTheme::accent.brighter (0.3f) : (highlighted ? kmTheme::accent : kmTheme::panelEdge));
    g.drawRoundedRectangle (r, 6.0f, 1.5f);
    g.setColour (on ? Colours::black : kmTheme::text);
    g.setFont (kmFont (16.0f));
    g.drawText (b.getButtonText(), r, Justification::centred);
}

void KMLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (down ? kmTheme::accent : kmTheme::panel);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (highlighted ? kmTheme::accent : kmTheme::panelEdge);
    g.drawRoundedRectangle (r, 4.0f, 1.2f);
}

Font KMLookAndFeel::getComboBoxFont (ComboBox&) { return kmFont (15.0f); }

//==============================================================================
void GainReductionMeter::setValues (float grDb, float outDb)
{
    gr = gr * 0.6f + grDb * 0.4f;                 // leichte Glättung fürs Auge
    grHold = jmax (gr, grHold - 0.25f);
    out = outDb;
    repaint();
}

void GainReductionMeter::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (kmTheme::textDim);
    g.setFont (kmFont (12.0f));
    g.drawText ("GR", r.removeFromTop (16.0f), Justification::centred);
    auto txt = r.removeFromBottom (18.0f);
    g.setColour (kmTheme::text);
    g.drawText ("-" + String (gr, 1), txt, Justification::centred);

    auto bar = r.reduced (r.getWidth() * 0.22f, 2.0f);
    g.setColour (kmTheme::panel);
    g.fillRoundedRectangle (bar, 4.0f);

    constexpr float maxDb = 30.0f;
    // Skala
    g.setFont (kmFont (9.0f, false));
    for (float db : { 3.f, 6.f, 10.f, 15.f, 20.f, 30.f })
    {
        const float yy = bar.getY() + bar.getHeight() * db / maxDb;
        g.setColour (kmTheme::panelEdge);
        g.drawHorizontalLine ((int) yy, bar.getX(), bar.getRight());
        g.setColour (kmTheme::textDim);
        g.drawText (String ((int) db), Rectangle<float> (bar.getRight() + 2, yy - 6, 20, 12), Justification::left);
    }

    // GR wächst von oben nach unten
    const float frac = jlimit (0.0f, 1.0f, gr / maxDb);
    auto fill = bar.withHeight (bar.getHeight() * frac);
    g.setGradientFill (ColourGradient (kmTheme::accent, bar.getX(), bar.getY(),
                                       kmTheme::accentHot, bar.getX(), bar.getY() + bar.getHeight() * 0.6f, false));
    g.fillRoundedRectangle (fill, 4.0f);

    const float holdY = bar.getY() + bar.getHeight() * jlimit (0.0f, 1.0f, grHold / maxDb);
    g.setColour (kmTheme::text);
    g.fillRect (bar.getX(), holdY - 1.0f, bar.getWidth(), 2.0f);

    // Clip-Hinweis am Ausgang
    if (out > -0.1f)
    {
        g.setColour (Colours::red);
        g.fillEllipse (bar.getCentreX() - 4, getHeight() - 30.0f, 8, 8);
    }
}

//==============================================================================
KMVocalPushEditor::KMVocalPushEditor (KMVocalPushProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

   #if KM_HAS_LOGO
    logo = ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
   #endif

    setupKnob (push, "push", "PUSH");
    setupKnob (gain, "gain", "GAIN");
    setupKnob (body, "body", "BODY");
    setupKnob (mix,  "mix",  "MIX");

    addAndMakeVisible (lofiButton);
    lofiAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "lofi", lofiButton);

    addAndMakeVisible (presetBox);
    presetBox.setJustificationType (Justification::centred);
    presetBox.onChange = [this] { presetChosen(); };
    refreshPresetList();

    for (auto* b : { &prevButton, &nextButton, &saveButton })
        addAndMakeVisible (b);
    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (+1); };
    saveButton.onClick = [this] { savePreset(); };

    addAndMakeVisible (meter);

    setSize (780, 460);
    startTimerHz (30);
}

KMVocalPushEditor::~KMVocalPushEditor() { setLookAndFeel (nullptr); }

void KMVocalPushEditor::setupKnob (Knob& k, const String& paramId, const String& name)
{
    k.slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (Slider::TextBoxBelow, false, 90, 20);
    k.slider.setRotaryParameters (MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
    addAndMakeVisible (k.slider);
    k.attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, paramId, k.slider);

    k.label.setText (name, dontSendNotification);
    k.label.setJustificationType (Justification::centred);
    k.label.setFont (kmFont (18.0f));
    addAndMakeVisible (k.label);
}

//------------------------------------------------------------------------------
// Preset-IDs: 1..N = Factory, 1000+i = Nutzer-Preset i
void KMVocalPushEditor::refreshPresetList()
{
    presetBox.clear (dontSendNotification);
    const auto& fp = KMVocalPushProcessor::factoryPresets();
    presetBox.addSectionHeading ("FACTORY");
    for (int i = 0; i < (int) fp.size(); ++i)
        presetBox.addItem (String::fromUTF8 (fp[(size_t) i].name), i + 1);

    userPresetFiles = KMVocalPushProcessor::userPresetFolder().findChildFiles (File::findFiles, false, "*.kmpreset");
    userPresetFiles.sort();
    if (! userPresetFiles.isEmpty())
    {
        presetBox.addSectionHeading ("USER");
        for (int i = 0; i < userPresetFiles.size(); ++i)
            presetBox.addItem (userPresetFiles[i].getFileNameWithoutExtension(), 1000 + i);
    }
    presetBox.setText ("PRESETS", dontSendNotification);
}

void KMVocalPushEditor::presetChosen()
{
    const int id = presetBox.getSelectedId();
    if (id >= 1000)       proc.loadUserPreset (userPresetFiles[id - 1000]);
    else if (id >= 1)     proc.setCurrentProgram (id - 1);
}

void KMVocalPushEditor::stepPreset (int delta)
{
    const int n = presetBox.getNumItems();
    if (n == 0) return;
    int idx = presetBox.getSelectedItemIndex();
    idx = (idx < 0) ? 0 : (idx + delta + n) % n;
    presetBox.setSelectedItemIndex (idx, sendNotificationSync);
}

void KMVocalPushEditor::savePreset()
{
    chooser = std::make_unique<FileChooser> ("Preset speichern",
                                             KMVocalPushProcessor::userPresetFolder().getChildFile ("Mein Preset.kmpreset"),
                                             "*.kmpreset");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == File()) return;
                              f = f.withFileExtension ("kmpreset");
                              if (proc.saveUserPreset (f))
                              {
                                  refreshPresetList();
                                  presetBox.setText (f.getFileNameWithoutExtension(), dontSendNotification);
                              }
                          });
}

void KMVocalPushEditor::timerCallback()
{
    meter.setValues (proc.grMeterDb.load(), proc.outMeterDb.load());
}

//------------------------------------------------------------------------------
void KMVocalPushEditor::paint (Graphics& g)
{
    g.fillAll (kmTheme::background);

    // dezente diagonale Struktur im Hintergrund
    g.setColour (Colours::white.withAlpha (0.018f));
    for (int i = -getHeight(); i < getWidth(); i += 14)
        g.drawLine ((float) i, (float) getHeight(), (float) (i + getHeight()), 0.0f, 1.0f);

    // Header
    auto header = getLocalBounds().removeFromTop (78).toFloat();
    g.setGradientFill (ColourGradient (Colour (0xff1c1c21), 0, 0, kmTheme::background, 0, header.getBottom(), false));
    g.fillRect (header);
    g.setColour (kmTheme::accent);
    g.fillRect (header.removeFromBottom (3.0f));

    auto left = Rectangle<float> (22, 12, 330, 54);
    if (logo.isValid())
    {
        g.drawImage (logo, left.removeFromLeft (left.getHeight() * logo.getWidth() / (float) logo.getHeight()),
                     RectanglePlacement::xLeft | RectanglePlacement::onlyReduceInSize);
    }
    else
    {
        g.setColour (kmTheme::text);
        g.setFont (kmFont (30.0f));
        g.drawText ("KIESEMUSIC", left.removeFromTop (34), Justification::left);
        g.setColour (kmTheme::textDim);
        g.setFont (kmFont (11.0f));
        g.drawText ("RECORDING STUDIO", left, Justification::left);
    }

    auto right = Rectangle<float> ((float) getWidth() - 320, 12, 300, 54);
    g.setColour (kmTheme::accent);
    g.setFont (kmFont (30.0f));
    g.drawText ("VOCAL PUSH", right.removeFromTop (34), Justification::right);
    g.setColour (kmTheme::textDim);
    g.setFont (kmFont (11.0f));
    g.drawText (kStar + " MAXIMUM QUALITY " + kStar, right, Justification::right);

    // Panel hinter den Reglern
    auto panel = getLocalBounds().toFloat().withTrimmedTop (128).withTrimmedBottom (34).reduced (18, 0);
    g.setColour (kmTheme::panel.withAlpha (0.85f));
    g.fillRoundedRectangle (panel, 12.0f);
    g.setColour (kmTheme::panelEdge);
    g.drawRoundedRectangle (panel, 12.0f, 1.2f);

    // Footer
    g.setColour (kmTheme::textDim);
    g.setFont (kmFont (11.0f, false));
    g.drawText ("kiesemusic.de", getLocalBounds().removeFromBottom (28).reduced (22, 0), Justification::centredRight);
}

void KMVocalPushEditor::resized()
{
    auto area = getLocalBounds();
    area.removeFromTop (78);

    // Preset-Leiste
    auto bar = area.removeFromTop (50).reduced (190, 10);
    prevButton.setBounds (bar.removeFromLeft (32));
    saveButton.setBounds (bar.removeFromRight (64));
    bar.removeFromRight (6);
    nextButton.setBounds (bar.removeFromRight (32));
    bar.reduce (6, 0);
    presetBox.setBounds (bar);

    area.removeFromBottom (34);
    area = area.reduced (30, 14);

    meter.setBounds (area.removeFromRight (70));
    area.removeFromRight (10);

    auto placeKnob = [] (Knob& k, Rectangle<int> r)
    {
        k.label.setBounds (r.removeFromTop (24));
        k.slider.setBounds (r);
    };

    const int w = area.getWidth();
    auto gainArea = area.removeFromLeft (w / 4);
    auto pushArea = area.removeFromLeft (w * 3 / 8);
    auto rightCol = area;

    placeKnob (gain, gainArea.withSizeKeepingCentre (gainArea.getWidth(), 170));
    placeKnob (push, pushArea);

    auto top = rightCol.removeFromTop (rightCol.getHeight() / 2);
    auto bodyR = top.removeFromLeft (top.getWidth() / 2);
    placeKnob (body, bodyR);
    placeKnob (mix,  top);
    lofiButton.setBounds (rightCol.withSizeKeepingCentre (110, 40));
}
