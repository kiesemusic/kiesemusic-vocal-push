// KieseMusic Vocal Push – Kompression pro Harmonie-Stimme (VELVET)
// Jede Stimme hat ihren eigenen Kompressor VOR Pegel/Panorama: alle Stimmen werden gleich behandelt,
// egal wie laut sie im Chor eingestellt sind. Die mittlere Lautstärke bleibt gleich – nur die Dynamik ändert sich.
// Wird mit dem Signal 20 ms "aus der Zukunft" gefüttert (fertig berechnete Stimmen) und liefert es zeitrichtig zurück.
#pragma once
#include "KMVelvet.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace km
{
class VoiceComp
{
public:
    void prepare (double f)
    {
        fs = f; vel.prepare (fs); look = vel.latencySamples();
        dl.assign ((size_t) look + 1, 0.0f); dp = 0; w = 0; inPw = outPw = 1e-6; warm = false;
        wC = 1.0 - std::exp (-1.0 / (0.05 * fs)); pwC = 1.0 - std::exp (-1.0 / (2.5 * fs));
    }
    int lookahead() const { return look; }
    // xFuture = Stimme 'lookahead' Samples voraus, amt 0..1 -> zeitrichtige, komprimierte Stimme
    inline float process (float xFuture, float amt)
    {
        const float dry = dl[(size_t) dp]; dl[(size_t) dp] = xFuture; dp = (dp + 1) % (look + 1);
        const double wt = std::min (1.0, amt * 4.0);                  // 0 % = unverändert, ab 25 % voll VELVET
        w += wC * (wt - w);
        if (wt <= 0.0 && w < 1e-4) { if (warm) { vel.prepare (fs); warm = false; inPw = outPw = 1e-6; } return dry; }
        double l = xFuture, r = xFuture;
        vel.setAmount (amt); vel.process (l, r); warm = true;
        // Lautheit angleichen (langsam): Kompression ändert die Dynamik, nicht die Gesamtlautstärke der Stimme
        if (std::abs (dry) > 1e-4 || std::abs (l) > 1e-4) { inPw += pwC * ((double) dry * dry - inPw); outPw += pwC * (l * l - outPw); }
        const double comp = std::clamp (std::sqrt ((inPw + 1e-9) / (outPw + 1e-9)), 0.1, 4.0);
        return (float) (dry + w * (l * comp - dry));
    }
private:
    double fs = 48000, w = 0, wC = 0.001, inPw = 1e-6, outPw = 1e-6, pwC = 1e-5;
    Velvet vel; int look = 960, dp = 0; bool warm = false;
    std::vector<float> dl;
};
} // namespace km
