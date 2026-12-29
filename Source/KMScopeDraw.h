// KieseMusic Vocal Mix Designer – Hilfen für die fein aufgelösten Effekt-Grafiken
// Liest die Messpunkte der Audio-Kette (km::ScopeRing) und fasst sie pro Bildschirm-Pixelspalte zusammen.
#pragma once
#include <JuceHeader.h>
#include "dsp/KMScope.h"

namespace kmscope
{
using namespace juce;

// Verlauf auf der Oberfläche (neueste Punkte zuletzt)
struct Hist
{
    static constexpr int N = 1600;                         // 8 s bei 200 Punkten/s
    std::array<km::ScopeFrame, N> f {};
    int pos = 0;
    uint32_t rd = 0;
    bool init = false;

    // alle neuen Punkte holen; Rückgabe: Anzahl
    int pull (const km::ScopeRing& ring)
    {
        const uint32_t w = ring.writeIndex();
        if (! init) { rd = w - std::min<uint32_t> (w, (uint32_t) N - 8); init = true; }   // beim Öffnen: was schon da ist, gleich zeigen
        if (w - rd > km::ScopeRing::kSize - 8) rd = w - (km::ScopeRing::kSize - 8);   // Oberfläche war lange weg
        int n = 0;
        while (rd != w) { f[(size_t) pos] = ring.at (rd); pos = (pos + 1) % N; ++rd; ++n; }
        return n;
    }
    // k = 0: neuester Punkt
    const km::ScopeFrame& ago (int k) const { return f[(size_t) ((pos - 1 - k + 2 * N) % N)]; }
};

// Für jede Pixelspalte (links alt, rechts neu) den Bereich der Messpunkte [k0, k1) liefern
template <typename Fn>
inline void columns (Rectangle<float> r, double seconds, float step, Fn&& fn)
{
    const int frames = jmin (Hist::N - 1, (int) (seconds * km::kScopeRate));
    const int cols = jmax (1, (int) (r.getWidth() / step));
    for (int c = 0; c < cols; ++c)
    {
        const int k0 = (int) ((double) (cols - 1 - c) * frames / cols);
        int k1 = (int) ((double) (cols - c) * frames / cols);
        if (k1 <= k0) k1 = k0 + 1;
        fn (r.getX() + (c + 0.5f) * r.getWidth() / cols, k0, k1);
    }
}

inline float yOf (Rectangle<float> r, float v, float lo, float hi)
{
    return r.getBottom() - jlimit (0.0f, 1.0f, (v - lo) / (hi - lo)) * r.getHeight();
}

// feine waagrechte Hilfslinien (z. B. alle 12 dB)
inline void hGrid (Graphics& g, Rectangle<float> r, float lo, float hi, float step)
{
    g.setColour (Colours::white.withAlpha (0.05f));
    for (float v = std::ceil (lo / step) * step; v <= hi + 0.01f; v += step)
        g.fillRect (r.getX(), std::round (yOf (r, v, lo, hi)), r.getWidth(), 1.0f);
}

inline void dashedH (Graphics& g, float x0, float x1, float y, Colour c, float dash = 3.0f)
{
    g.setColour (c);
    for (float x = x0; x < x1; x += dash * 2.0f) g.fillRect (x, y, jmin (dash, x1 - x), 1.0f);
}

// Schrift in den kleinen Screens: wächst mit der Schriftgröße mit, aber höchstens um 15 % (sonst passt nichts mehr hinein)
inline Font screenFont (float size, bool bold) { const float s = kmui::fontScale(); return kmui::font (size * jmin (s, 1.15f) / s, bold); }
inline void tag (Graphics& g, Rectangle<float> r, const String& s, Justification j, Colour c, float size = 8.0f, bool bold = false)
{
    g.setColour (c); g.setFont (screenFont (size, bold)); g.drawText (s, r, j, false);
}

// wie tag(), aber mit dunklem Hintergrund (lesbar über Kurven)
inline void tagBg (Graphics& g, Rectangle<float> r, const String& s, Justification j, Colour c, float size = 8.0f, bool bold = false)
{
    const auto f = screenFont (size, bold);
    const float w = GlyphArrangement::getStringWidth (f, s) + 4.0f, h = jmin (r.getHeight(), size + 2.0f);
    float x = r.getX();
    if (j.testFlags (Justification::right)) x = r.getRight() - w; else if (j.testFlags (Justification::horizontallyCentred)) x = r.getCentreX() - w * 0.5f;
    float y = r.getY();
    if (j.testFlags (Justification::bottom)) y = r.getBottom() - h; else if (j.testFlags (Justification::verticallyCentred)) y = r.getCentreY() - h * 0.5f;
    const Rectangle<float> box (x, y, w, h);
    g.setColour (Colour (0xff07080b).withAlpha (0.78f)); g.fillRoundedRectangle (box, 2.0f);
    g.setColour (c); g.setFont (f); g.drawText (s, box, Justification::centred, false);
}

// logarithmische Frequenzachse
inline float xOfHz (Rectangle<float> r, double hz, double lo, double hi)
{
    return r.getX() + (float) (std::log (hz / lo) / std::log (hi / lo)) * r.getWidth();
}
inline String hzText (double hz) { return hz >= 1000.0 ? (String (hz / 1000.0, hz >= 10000.0 || std::fmod (hz, 1000.0) < 1.0 ? 0 : 1) + "k") : String (roundToInt (hz)); }

} // namespace kmscope
