// KieseMusic Vocal Mix Designer – Marke: Schrift-Logo (wie Session Director) und Start-Animation
// Schrift "Marke" = Montserrat SemiBold (600) / Bold (700), SIL Open Font License.
// Logo oben links: "KIESEMUSIC" klein und gesperrt, darunter groß der Plugin-Name.
// Start-Animation 1:1 nach dem Session Director (oberflaeche/intro.js): Name baut sich in der Mitte auf (1,7 s),
// steht kurz (0,55 s) und fliegt Buchstabe für Buchstabe in die Kopfzeile (0,75 s). Nur beim ersten Öffnen
// nach dem Start der DAW, ein Klick oder eine Taste überspringt sie.
#pragma once
#include <JuceHeader.h>
#include <vector>
#include <cmath>
#if KM_HAS_BRANDFONT
 #include "BinaryData.h"
#endif

namespace kmbrand
{
    using namespace juce;

    inline const char* kTitle = "VOCAL MIX DESIGNER";
    inline const char* kMaker = "KIESEMUSIC";

    // Farben wie im Session Director
    inline const Colour cDeck   { 0xff111318 };   // Hintergrund der Animation
    inline const Colour cTitle  { 0xfff4f4f5 };   // Name
    inline const Colour cMakerA { 0xffd3d6da };   // KIESEMUSIC in der Animation
    inline const Colour cMakerH { 0xffc3c6cb };   // KIESEMUSIC im Logo
    inline const Colour cLine   { 0xff7f8790 };   // Linie unter dem Namen

    inline Typeface::Ptr face (int weight)
    {
       #if KM_HAS_BRANDFONT
        static Typeface::Ptr f6 = Typeface::createSystemTypefaceFor (BinaryData::marke6_ttf, BinaryData::marke6_ttfSize);
        static Typeface::Ptr f7 = Typeface::createSystemTypefaceFor (BinaryData::marke7_ttf, BinaryData::marke7_ttfSize);
        return weight >= 700 ? f7 : f6;
       #else
        ignoreUnused (weight);
        return nullptr;
       #endif
    }
    inline Font brandFont (int weight, float size)
    {
        if (auto f = face (weight)) return Font (FontOptions (f).withHeight (size));
        return Font (FontOptions (size, weight >= 700 ? Font::bold : Font::plain));
    }

    // Text mit fester Sperrung: x-Position jedes Zeichens (Grundlinie links) und sichtbare Breite (ohne letzte Sperrung)
    struct Laid { String text; Font font; std::vector<float> x; float width = 0, tracking = 0; };
    inline Laid layout (const String& s, const Font& f, float tracking)
    {
        Laid L; L.text = s; L.font = f; L.tracking = tracking;
        const int n = s.length();
        GlyphArrangement ga; ga.addLineOfText (f, s, 0, 0);       // mit Unterschneidung (Kerning) wie im Browser
        if (ga.getNumGlyphs() == n && n > 0)
        {
            for (int i = 0; i < n; ++i) L.x.push_back (ga.getGlyph (i).getLeft() + tracking * (float) i);
            L.width = ga.getGlyph (n - 1).getRight() + tracking * (float) (n - 1);
            return L;
        }
        float x = 0;                                              // Ersatz: Zeichen einzeln vorrücken
        for (int i = 0; i < n; ++i)
        {
            L.x.push_back (x);
            x += GlyphArrangement::getStringWidth (f, s.substring (i, i + 1)) + tracking;
        }
        L.width = x - tracking;
        return L;
    }
    inline void drawChar (Graphics& g, const Font& f, const String& c, float x, float yBase, float scale = 1.0f)
    {
        if (c == " ") return;
        GlyphArrangement ga; ga.addLineOfText (f, c, 0, 0);
        Path p; ga.createPath (p);
        p.applyTransform (AffineTransform::scale (scale).translated (x, yBase));
        g.fillPath (p);
    }

    // ---- Logo oben links (Kopfzeile). Maße wie im Session Director (KIESEMUSIC 10 px über dem Namen 18 px, 4 px Abstand),
    // hier mit Faktor k. KIESEMUSIC wird so gesperrt, dass es genau so breit ist wie der Name.
    struct Logo
    {
        Laid maker, title; float x = 0, yMaker = 0, yTitle = 0;
    };
    inline Logo logoLayout (float x, float yTop, float k)
    {
        Logo L;
        L.title = layout (kTitle, brandFont (700, 18.0f * k), -0.36f * k);
        auto m0 = layout (kMaker, brandFont (600, 10.0f * k), 0.0f);
        const int n = String (kMaker).length();
        const float tr = n > 1 ? (L.title.width - m0.width) / (float) (n - 1) : 0.0f;
        L.maker = layout (kMaker, brandFont (600, 10.0f * k), tr);
        L.x = x;
        L.yMaker = yTop + L.maker.font.getAscent();                       // Zeilenhöhe 1: Grundlinie = Oberkante + Oberlänge
        L.yTitle = yTop + 10.0f * k + 4.0f * k + L.title.font.getAscent();
        return L;
    }
    inline void drawLogo (Graphics& g, const Logo& L)
    {
        g.setColour (cMakerH);
        for (int i = 0; i < L.maker.text.length(); ++i) drawChar (g, L.maker.font, L.maker.text.substring (i, i + 1), L.x + L.maker.x[(size_t) i], L.yMaker);
        g.setColour (cTitle);
        for (int i = 0; i < L.title.text.length(); ++i) drawChar (g, L.title.font, L.title.text.substring (i, i + 1), L.x + L.title.x[(size_t) i], L.yTitle);
    }

    // Läuft die Start-Animation gerade? (dann zeichnet die Kopfzeile das Logo nicht – es fliegt erst hinein)
    inline bool& introActive() { static bool a = false; return a; }
    inline bool& introShown()  { static bool s = false; return s; }   // pro DAW-Sitzung nur einmal

    // ---- Start-Animation als Überlagerung über dem ganzen Editor
    class Intro : public Component, private Timer
    {
    public:
        // logoInEditor: Lage des Logos in Editor-Koordinaten (x, yTop, Faktor k) – dahin fliegen die Buchstaben
        Intro (std::function<Logo()> logoTarget, std::function<void()> finished)
            : target (std::move (logoTarget)), onDone (std::move (finished))
        {
            setInterceptsMouseClicks (true, false);
            setWantsKeyboardFocus (true);
            introActive() = true; introShown() = true;
            startTimerHz (60);
            last = Time::getMillisecondCounterHiRes();
        }
        ~Intro() override { introActive() = false; }

       #if KM_SHOT_BUILD
        void setTimeForShot (float s) { t = s; }          // nur im Bildschirmfoto-Werkzeug: Bild für Bild aufnehmen
       #endif
        void mouseDown (const MouseEvent&) override { skip(); }
        bool keyPressed (const KeyPress&) override { skip(); return true; }

        void paint (Graphics& g) override
        {
            const float w = (float) getWidth(), h = (float) getHeight();
            if (w < 10 || h < 10) return;
            const float G = jmin (w / 1440.0f, h / 900.0f) * 84.0f, X = w / 2, Y = h * 0.527f;
            auto title = layout (kTitle, brandFont (700, G), -0.0202f * G);
            auto maker0 = layout (kMaker, brandFont (600, G * 0.4f), G * 0.262f);
            // KIESEMUSIC genau so breit wie der Name (wie im Logo)
            const int nm = String (kMaker).length();
            auto maker = layout (kMaker, brandFont (600, G * 0.4f), maker0.tracking + (title.width - maker0.width) / (float) jmax (1, nm - 1));
            const Logo L = target();
            const float LW = title.width;

            const float D = 1.7f, HALT = 0.55f, FL = 0.75f;
            const float T = jmin (t, D), a = aus (p (T, 0, 1.35f)), u = p (t, D + HALT, FL), e = bei (u);

            g.setColour (cDeck.withAlpha (fadeOut * (1.0f - bei (p (u, 0.15f, 0.75f)))));
            g.fillAll();

            auto draw = [&] (const Laid& lay, float baseY, bool isTitle, const Laid& tgt, float tx, float ty)
            {
                const float b = lay.width;
                for (int i = 0; i < lay.text.length(); ++i)
                {
                    const String c = lay.text.substring (i, i + 1);
                    if (c == " ") continue;
                    float x = X - b / 2 + lay.x[(size_t) i], y = baseY, o;
                    if (! isTitle) { x = X + (x - X) * mix (0.62f, 1.0f, a); o = p (T, 0, 0.7f); }
                    else
                    {
                        const float k = aus (p (T, 0.35f + std::abs (x - X) / LW * 0.35f, 0.8f));
                        y += (1 - k) * G * 0.167f; o = k;
                    }
                    float sc = 1.0f;
                    if (u > 0 && i < (int) tgt.x.size())
                    {
                        const float zg = tgt.font.getHeight() / lay.font.getHeight();
                        x = mix (x, tx + tgt.x[(size_t) i], e); y = mix (y, ty, e); sc = mix (1.0f, zg, e); o = 1;
                    }
                    else if (u > 0) o = 1 - u;
                    g.setColour ((isTitle ? cTitle : cMakerA).withAlpha (o * fadeOut));
                    drawChar (g, lay.font, c, x, y, sc);
                }
            };
            draw (title, Y, true, L.title, L.x, L.yTitle);
            draw (maker, Y - G * 1.073f, false, L.maker, L.x, L.yMaker);
            // Linie unter dem Namen
            const float len = aus (p (T, 0.95f, 0.7f)) * LW * 0.144f * (1 - e), lo = 1 - p (u, 0, 0.4f);
            if (len > 0.5f && lo > 0)
            {
                g.setColour (cLine.withAlpha (lo * fadeOut));
                g.fillRect (X - len / 2, Y + G * 0.43f - G * 0.022f, len, G * 0.044f);
            }
        }

    private:
        static float p (float t, float a, float d) { return jlimit (0.0f, 1.0f, (t - a) / d); }
        static float aus (float x) { return 1 - std::pow (1 - x, 3.0f); }
        static float bei (float x) { return x < 0.5f ? 4 * x * x * x : 1 - std::pow (2 - 2 * x, 3.0f) / 2; }
        static float mix (float a, float b, float t) { return a + (b - a) * t; }

        void timerCallback() override
        {
            const double now = Time::getMillisecondCounterHiRes();
            const float dt = (float) jmin (0.05, (now - last) / 1000.0);
            last = now;
            if (skipping) { fadeOut = jmax (0.0f, fadeOut - dt / 0.18f); if (fadeOut <= 0) { finish(); return; } }
            else t += dt;
            if (! skipping && t >= 1.7f + 0.55f + 0.75f) { finish(); return; }
            repaint();
        }
        void skip() { if (! skipping) { skipping = true; finishEarly = true; } }
        void finish()
        {
            stopTimer();
            introActive() = false;
            auto cb = onDone;
            if (cb) MessageManager::callAsync (cb);
        }

        std::function<Logo()> target;
        std::function<void()> onDone;
        float t = 0, fadeOut = 1.0f;
        bool skipping = false, finishEarly = false;
        double last = 0;
    };
}
