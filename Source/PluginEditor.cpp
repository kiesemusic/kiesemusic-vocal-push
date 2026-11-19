#include "PluginEditor.h"
#if KM_HAS_LOGO
 #include "BinaryData.h"
#endif

using namespace juce;
using namespace kmui;

static float param (KMVocalPushProcessor& p, const String& id) { return p.apvts.getRawParameterValue (id)->load(); }

//==============================================================================
// MAIN
MainPage::MainPage (KMVocalPushProcessor& p)
    : proc (p),
      push (p.apvts, pid::push, "PUSH", 20.0f), gain (p.apvts, pid::gain, "GAIN"), tone (p.apvts, pid::tone, "TONE"),
      body (p.apvts, pid::body, "BODY"), mix (p.apvts, pid::mix, "MIX"),
      rider (p.apvts, pid::rider, "INPUT RIDER"), limiter (p.apvts, pid::limiter, "LIMITER")
{
    for (auto* c : std::initializer_list<Component*> { &push, &gain, &tone, &body, &mix, &rider, &limiter })
        addAndMakeVisible (c);
    rider.setTooltip ("Gleicht laute und leise Passagen vor der Kompression automatisch an");
    limiter.setTooltip ("Sicherheits-Limiter am Ausgang (-0,5 dBFS)");
}

void MainPage::paint (Graphics& g)
{
    fillPanel (g, getLocalBounds().toFloat().reduced (2));
    auto c = push.getBounds().toFloat().getCentre().translated (0, 10);
    g.setGradientFill (ColourGradient (col::orange.withAlpha (0.13f), c.x, c.y, Colours::transparentBlack, c.x + 190, c.y, true));
    g.fillEllipse (Rectangle<float> (380, 380).withCentre (c));

    g.setColour (col::dim); g.setFont (font (10.0f, false));
    g.drawText ("UPWARD + DOWNWARD  |  LOOKAHEAD", push.getBounds().toFloat().withY ((float) push.getBottom()).withHeight (16), Justification::centred);
}

void MainPage::resized()
{
    auto r = getLocalBounds().reduced (18, 14);
    auto bottom = r.removeFromBottom (36);
    const int colW = r.getWidth() / 4;
    auto left = r.removeFromLeft (colW), right = r.removeFromRight (colW);
    auto centre = r;

    push.setBounds (centre.withSizeKeepingCentre (jmin (centre.getWidth(), 300), jmin (centre.getHeight() - 16, 320)).translated (0, -8));
    gain.setBounds (left.removeFromTop (left.getHeight() / 2).reduced (8, 4));
    tone.setBounds (left.reduced (8, 4));
    body.setBounds (right.removeFromTop (right.getHeight() / 2).reduced (8, 4));
    mix.setBounds (right.reduced (8, 4));

    auto tb = bottom.withSizeKeepingCentre (300, 30);
    rider.setBounds (tb.removeFromLeft (145));
    limiter.setBounds (tb.removeFromRight (145));
}

void MainPage::tick() {}

//==============================================================================
// CLEAN-UP
CleanPage::CleanPage (KMVocalPushProcessor& p)
    : proc (p), deess (p.apvts, pid::deess, "DE-ESSER", 15.0f), deharsh (p.apvts, pid::deharsh, "DE-HARSH", 15.0f)
{
    for (auto* c : std::initializer_list<Component*> { &deess, &deharsh, &deessBar, &harsh })
        addAndMakeVisible (c);
}

void CleanPage::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2);
    auto l = r.removeFromLeft (r.getWidth() * 0.4f);
    r.removeFromLeft (10);
    fillPanel (g, l); fillPanel (g, r);
    sectionTitle (g, l.reduced (14, 8).removeFromTop (16), "DE-ESSER");
    sectionTitle (g, r.reduced (14, 8).removeFromTop (16), "DE-HARSH  -  DYNAMIC RESONANCE SUPPRESSOR");
    g.setColour (col::dim.withAlpha (0.7f)); g.setFont (font (10.0f, false));
    g.drawFittedText (String::fromUTF8 ("Findet stechende Resonanzen zwischen 1,2 und 14 kHz und senkt nur diese schmalbandig und dynamisch ab."),
                      r.reduced (16, 0).removeFromBottom (40).toNearestInt(), Justification::centred, 2);
}

void CleanPage::resized()
{
    auto r = getLocalBounds().reduced (2);
    auto l = r.removeFromLeft ((int) (r.getWidth() * 0.4f));
    r.removeFromLeft (10);

    l = l.reduced (16, 30);
    deessBar.setBounds (l.removeFromBottom (22).reduced (10, 0));
    deess.setBounds (l.withSizeKeepingCentre (jmin (l.getWidth(), 200), jmin (l.getHeight(), 220)));

    r = r.reduced (16, 30);
    r.removeFromBottom (36);
    auto kb = r.removeFromLeft (200);
    deharsh.setBounds (kb.withSizeKeepingCentre (190, jmin (kb.getHeight(), 220)));
    harsh.setBounds (r.reduced (10, 20));
}

void CleanPage::tick()
{
    deessBar.setValue (proc.meters.deess.load());
    float c[24];
    for (int i = 0; i < 24; ++i) c[i] = proc.meters.harsh[(size_t) i].load();
    harsh.setCuts (c, 24);
}

//==============================================================================
// COLOR
ColorPage::ColorPage (KMVocalPushProcessor& p)
    : proc (p),
      satType (p.apvts, pid::satType, choices::sat, 0, false),
      satAmt (p.apvts, pid::satAmt, "SATURATION"),
      lofiType (p.apvts, pid::lofiType, StringArray { "PHONE", "RADIO", "MEGA", "VINTAGE", "CRUSH", "DESTROY" }, 1, true),
      lofiAmt (p.apvts, pid::lofiAmt, "LOFI AMOUNT"),
      width (p.apvts, pid::width, "DOUBLER")
{
    for (auto* c : std::initializer_list<Component*> { &satType, &satAmt, &satBar, &lofiType, &lofiAmt, &lofiBar, &width })
        addAndMakeVisible (c);
    width.setTooltip ("Kuenstliche Doppelung - macht die Stimme breiter");
}

void ColorPage::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2);
    auto top = r.removeFromTop (r.getHeight() * 0.5f - 5); r.removeFromTop (10);
    auto dbl = r.removeFromRight (180); r.removeFromRight (10);
    fillPanel (g, top); fillPanel (g, r); fillPanel (g, dbl);
    sectionTitle (g, top.reduced (14, 8).removeFromTop (16), "SATURATION / DISTORTION");
    sectionTitle (g, r.reduced (14, 8).removeFromTop (16), "LOFI  -  KLICK AUF AKTIVEN TYP = AUS");
    sectionTitle (g, dbl.reduced (14, 8).removeFromTop (16), "DOUBLER / WIDENER");
}

void ColorPage::resized()
{
    auto r = getLocalBounds().reduced (2);
    auto top = r.removeFromTop (r.getHeight() / 2 - 5); r.removeFromTop (10);
    auto dbl = r.removeFromRight (180); r.removeFromRight (10);

    auto t = top.reduced (16, 26);
    auto tk = t.removeFromRight (150);
    satAmt.setBounds (tk.withSizeKeepingCentre (140, jmin (tk.getHeight() + 16, 150)));
    satType.setBounds (t.removeFromTop (t.getHeight() / 2 + 6).withSizeKeepingCentre (t.getWidth() - 20, 40));
    satBar.setBounds (t.withSizeKeepingCentre (t.getWidth() - 40, 20));

    auto b = r.reduced (16, 26);
    auto bk = b.removeFromRight (150);
    lofiAmt.setBounds (bk.withSizeKeepingCentre (140, jmin (bk.getHeight() + 16, 150)));
    lofiType.setBounds (b.removeFromTop (b.getHeight() / 2 + 6).withSizeKeepingCentre (b.getWidth() - 20, 40));
    lofiBar.setBounds (b.withSizeKeepingCentre (b.getWidth() - 40, 20));

    width.setBounds (dbl.reduced (14, 30).withSizeKeepingCentre (150, 160));
}

void ColorPage::tick()
{
    satBar.setValue (param (proc, pid::satAmt) > 0.05f ? proc.meters.sat.load() : 0.0f);
    lofiBar.setValue (proc.meters.lofi.load());
    const bool lofiOn = (int) param (proc, pid::lofiType) != 0;
    lofiAmt.setAlpha (lofiOn ? 1.0f : 0.45f);
}

//==============================================================================
// SPACE
SpacePage::SpacePage (KMVocalPushProcessor& p)
    : proc (p),
      dlyOn (p.apvts, pid::dlyOn, "DELAY"), dlyType (p.apvts, pid::dlyType, choices::dly), dlyDiv (p.apvts, pid::dlyDiv, choices::div),
      dlyFb (p.apvts, pid::dlyFb, "FEEDBACK"), dlyMix (p.apvts, pid::dlyMix, "MIX"), dlyDuck (p.apvts, pid::dlyDuck, "DUCKING"),
      revOn (p.apvts, pid::revOn, "REVERB"), revType (p.apvts, pid::revType, choices::rev),
      revSize (p.apvts, pid::revSize, "SIZE"), revMix (p.apvts, pid::revMix, "MIX"), revDuck (p.apvts, pid::revDuck, "DUCKING")
{
    for (auto* c : std::initializer_list<Component*> { &dlyOn, &dlyType, &dlyDiv, &dlyFb, &dlyMix, &dlyDuck, &dlyView,
                                                       &revOn, &revType, &revSize, &revMix, &revDuck, &revView, &bpmLabel })
        addAndMakeVisible (c);
    bpmLabel.setFont (font (10.0f, false));
    bpmLabel.setColour (Label::textColourId, col::dim);
    bpmLabel.setJustificationType (Justification::centredRight);
    dlyDuck.setTooltip ("Drueckt das Delay runter, solange gesungen wird");
    revDuck.setTooltip ("Drueckt den Hall runter, solange gesungen wird");
}

void SpacePage::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2);
    auto l = r.removeFromLeft (r.getWidth() * 0.5f - 5); r.removeFromLeft (10);
    fillPanel (g, l); fillPanel (g, r);
}

void SpacePage::resized()
{
    auto r = getLocalBounds().reduced (2);
    auto l = r.removeFromLeft (r.getWidth() / 2 - 5); r.removeFromLeft (10);

    auto layout = [] (Rectangle<int> a, Component& on, Component& type, Component* div, Component& view,
                      Component& k1, Component& k2, Component& k3)
    {
        a = a.reduced (14, 12);
        a.removeFromBottom (14);
        auto head = a.removeFromTop (30);
        on.setBounds (head.removeFromLeft (100));
        head.removeFromLeft (8);
        if (div != nullptr) { div->setBounds (head.removeFromRight (80)); head.removeFromRight (6); }
        type.setBounds (head);
        a.removeFromTop (10);
        view.setBounds (a.removeFromTop (70));
        a.removeFromTop (8);
        const int w = a.getWidth() / 3;
        k1.setBounds (a.removeFromLeft (w).reduced (4));
        k2.setBounds (a.removeFromLeft (w).reduced (4));
        k3.setBounds (a.reduced (4));
    };
    layout (l, dlyOn, dlyType, &dlyDiv, dlyView, dlyFb, dlyMix, dlyDuck);
    layout (r, revOn, revType, nullptr, revView, revSize, revMix, revDuck);
    bpmLabel.setBounds (l.getX() + 14, l.getBottom() - 20, l.getWidth() - 28, 14);
}

void SpacePage::tick()
{
    const bool dOn = param (proc, pid::dlyOn) > 0.5f, rOn = param (proc, pid::revOn) > 0.5f;
    dlyView.setState (dOn, param (proc, pid::dlyFb) / 100.0f, proc.meters.dly.load(), proc.meters.dlyDuck.load());
    revView.setState (rOn, param (proc, pid::revSize) / 100.0f, proc.meters.rev.load(), proc.meters.revDuck.load());
    dlyDiv.setEnabled ((int) param (proc, pid::dlyType) != 5);   // Slapback hat feste Zeit
    bpmLabel.setText ("SYNC " + String (proc.meters.bpm.load(), 1) + " BPM", dontSendNotification);
    for (auto* c : std::initializer_list<Component*> { &dlyType, &dlyFb, &dlyMix, &dlyDuck }) c->setAlpha (dOn ? 1.0f : 0.5f);
    dlyDiv.setAlpha (dOn && dlyDiv.isEnabled() ? 1.0f : 0.5f);
    for (auto* c : std::initializer_list<Component*> { &revType, &revSize, &revMix, &revDuck }) c->setAlpha (rOn ? 1.0f : 0.5f);
}

//==============================================================================
// Tabs
void TabBar::paint (Graphics& g)
{
    const float w = (float) getWidth() / (float) names.size();
    for (int i = 0; i < names.size(); ++i)
    {
        auto full = Rectangle<float> (i * w, 0, w, (float) getHeight());
        auto r = full.reduced (3, 2);
        const bool sel = i == current;
        if (sel)
        {
            g.setGradientFill (ColourGradient (col::panel2.brighter (0.15f), r.getX(), r.getY(), col::panel2, r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 6.0f);
            auto line = r.removeFromBottom (3).reduced (10, 0);
            g.setGradientFill (ColourGradient (col::gold, line.getX(), 0, col::red, line.getRight(), 0, false));
            g.fillRoundedRectangle (line, 1.5f);
        }
        g.setColour (sel ? col::text : col::dim);
        g.setFont (font (13.0f));
        g.drawText (names[i], full, Justification::centred);
        if (active[(size_t) i])
        {
            GlyphArrangement ga; ga.addLineOfText (font (13.0f), names[i], 0, 0);
            const float tw = ga.getBoundingBox (0, -1, true).getWidth();
            const float cx = full.getCentreX() + tw * 0.5f + 10, cy = full.getCentreY();
            g.setColour (col::orange.withAlpha (0.35f)); g.fillEllipse (cx - 5, cy - 5, 10, 10);
            g.setColour (col::gold); g.fillEllipse (cx - 3, cy - 3, 6, 6);
        }
    }
}

void TabBar::mouseUp (const MouseEvent& e)
{
    const int i = jlimit (0, names.size() - 1, (int) (e.x / ((float) getWidth() / (float) names.size())));
    current = i; repaint();
    if (onChange) onChange (i);
}

//==============================================================================
KMVocalPushEditor::Content::Content (KMVocalPushProcessor& p)
    : proc (p), main (p), clean (p), color (p), space (p)
{
   #if KM_HAS_LOGO
    logo = ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
   #endif

    for (auto* c : std::initializer_list<Component*> { &tabs, &main, &clean, &color, &space, &gr, &inMeter, &outMeter,
                                                       &presetBox, &prev, &next, &save })
        addAndMakeVisible (c);

    tabs.onChange = [this] (int i) { showPage (i); };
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
    main.setVisible (i == 0); clean.setVisible (i == 1); color.setVisible (i == 2); space.setVisible (i == 3);
}

void KMVocalPushEditor::Content::paint (Graphics& g)
{
    g.fillAll (col::bg);
    g.setGradientFill (ColourGradient (col::red.withAlpha (0.10f), (float) getWidth() * 0.85f, 0, Colours::transparentBlack, (float) getWidth() * 0.4f, 400, true));
    g.fillRect (getLocalBounds());

    // Header
    auto header = Rectangle<float> (0, 0, (float) getWidth(), 78);
    g.setGradientFill (ColourGradient (Colour (0xff1b1b21), 0, 0, col::bg, 0, header.getBottom(), false));
    g.fillRect (header);
    auto line = header.removeFromBottom (2);
    g.setGradientFill (ColourGradient (col::gold, 0, 0, col::red, (float) getWidth(), 0, false));
    g.fillRect (line);

    if (logo.isValid())
        g.drawImage (logo, Rectangle<float> (18, 8, 124, 62), RectanglePlacement::xLeft | RectanglePlacement::yMid);
    else
    {
        g.setColour (col::text); g.setFont (font (24.0f));
        g.drawText ("KIESEMUSIC", Rectangle<float> (18, 8, 200, 62), Justification::centredLeft);
    }

    // Titel mit Markenverlauf
    GlyphArrangement ga; ga.addLineOfText (font (30.0f), "VOCAL PUSH", 0, 0);
    Path title; ga.createPath (title);
    auto tb = title.getBounds();
    title.applyTransform (AffineTransform::translation ((float) getWidth() - 22 - tb.getRight(), 34 - tb.getCentreY()));
    tb = title.getBounds();
    g.setGradientFill (ColourGradient (col::gold, tb.getX(), 0, col::red, tb.getRight(), 0, false));
    g.fillPath (title);
    g.setColour (col::dim); g.setFont (font (10.0f));
    g.drawText (String::fromUTF8 ("\xe2\x98\x86 MAXIMUM QUALITY \xe2\x98\x86"), Rectangle<float> (tb.getX() - 20, tb.getBottom() + 5, tb.getWidth() + 40, 12), Justification::centred);

    // Meter-Spalte
    fillPanel (g, Rectangle<float> ((float) getWidth() - 152, 132, 136, (float) getHeight() - 132 - 30));

    g.setColour (col::dim.withAlpha (0.6f)); g.setFont (font (10.0f, false));
    g.drawText ("kiesemusic.de", getLocalBounds().removeFromBottom (26).reduced (18, 0), Justification::centredRight);
    g.drawText ("KieseMusic Vocal Push v2.0", getLocalBounds().removeFromBottom (26).reduced (18, 0), Justification::centredLeft);
}

void KMVocalPushEditor::Content::resized()
{
    auto bar = Rectangle<int> (getWidth() / 2 - 190, 22, 380, 32);
    prev.setBounds (bar.removeFromLeft (32));
    save.setBounds (bar.removeFromRight (60)); bar.removeFromRight (6);
    next.setBounds (bar.removeFromRight (32));
    presetBox.setBounds (bar.reduced (6, 0));

    tabs.setBounds (16, 86, getWidth() - 32, 38);

    const auto pageArea = Rectangle<int> (16, 132, getWidth() - 16 - 152 - 10, getHeight() - 132 - 30);
    for (auto* pg : std::initializer_list<Component*> { &main, &clean, &color, &space }) pg->setBounds (pageArea);

    auto mc = Rectangle<int> (getWidth() - 152, 132, 136, getHeight() - 132 - 30).reduced (8, 10);
    auto lv = mc.removeFromBottom (110);
    inMeter.setBounds (lv.removeFromLeft (lv.getWidth() / 2));
    outMeter.setBounds (lv);
    gr.setBounds (mc.withTrimmedBottom (6));
}

void KMVocalPushEditor::Content::tick()
{
    auto& m = proc.meters;
    gr.setValues (m.grDown.load(), m.up.load(), m.limit.load());
    inMeter.setPeak (m.inPeak.load());
    outMeter.setPeak (m.outPeak.load());

    tabs.active[1] = param (proc, pid::deess) > 0.5f || param (proc, pid::deharsh) > 0.5f;
    tabs.active[2] = param (proc, pid::satAmt) > 0.5f || (int) param (proc, pid::lofiType) != 0 || param (proc, pid::width) > 0.5f;
    tabs.active[3] = param (proc, pid::dlyOn) > 0.5f || param (proc, pid::revOn) > 0.5f;
    tabs.repaint();

    if (clean.isVisible()) clean.tick();
    if (color.isVisible()) color.tick();
    if (space.isVisible()) space.tick();
}

// Presets: IDs 1..N Factory (nach Kategorie), 1000+ Nutzer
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
    : AudioProcessorEditor (&p), content (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (content);
    content.setSize (W, H);
    setResizable (true, true);
    setResizeLimits (W * 6 / 10, H * 6 / 10, W * 2, H * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) W / H);
    setSize (W, H);
    startTimerHz (30);
}

KMVocalPushEditor::~KMVocalPushEditor() { stopTimer(); setLookAndFeel (nullptr); }

void KMVocalPushEditor::resized()
{
    content.setTransform (AffineTransform::scale ((float) getWidth() / W, (float) getHeight() / H));
}

void KMVocalPushEditor::timerCallback() { content.tick(); }
