// KieseMusic Vocal Mix Designer – Messverläufe für die Effekt-Grafiken
// Die Audio-Kette legt alle ~5 ms einen Messpunkt ab (feste Speichergröße, keine Sperren, keine Speicheranforderung).
// Die Oberfläche liest alle neuen Punkte seit dem letzten Bild und zeichnet daraus fein aufgelöste Verläufe.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace km
{

// Ein Messpunkt der Kette (dB-Werte; -100 = Stille)
struct ScopeFrame
{
    // CLEAN UP
    float inDb = -100;                     // Eingangspegel (Spitze im Messfenster)
    float riderLvl = -100, riderRef = -100, riderGain = 0;   // Silbenpegel, Bezugspegel (Ziel), Korrektur
    float sibDb = -100, sibThr = 0, deessGr = 0;             // S-Bereich (ab 5,5 kHz), Schwelle, Absenkung
    float breathK = 0, breathGr = 0;                         // Atmer erkannt (0..1), Korrektur in dB
    float popGr = 0, click = 0;                              // Plopp-Absenkung (dB, <= 0), Klick (0..1)
    float drIn = -100, drOut = -100, drRed = 0;              // vor / nach DE-REVERB, stärkste Absenkung
    // COLOR
    float satIn = 0;                                         // Spitze vor der Sättigung (linear)
    float lofiOut = 0;                                       // LOFI-Ausgang (linear)
    // SPACE (PostChain)
    float fxIn = -100;                                       // Stimme in Delay/Hall (dB)
    float dlyWet = -100, dlyDuck = 0, revWet = -100, revDuck = 0;
    std::array<float, 12> cre {};                            // CREATIVE: Pegel je Ebene (dB)
};

// Ringspeicher: ein Schreiber (Audio), ein Leser (Oberfläche)
class ScopeRing
{
public:
    static constexpr uint32_t kSize = 2048, kMask = kSize - 1;     // ~10 s bei 200 Punkten/s
    void push (const ScopeFrame& f) noexcept
    {
        const uint32_t w = wIdx.load (std::memory_order_relaxed);
        buf[w & kMask] = f;
        wIdx.store (w + 1, std::memory_order_release);
    }
    uint32_t writeIndex() const noexcept { return wIdx.load (std::memory_order_acquire); }
    const ScopeFrame& at (uint32_t i) const noexcept { return buf[i & kMask]; }
private:
    std::array<ScopeFrame, kSize> buf {};
    std::atomic<uint32_t> wIdx { 0 };
};

// Rohe Samples (mono) für den Analyzer des MANUAL EQ – ein Schreiber (Audio), ein Leser (Oberfläche)
class SampleRing
{
public:
    static constexpr uint32_t kSize = 32768, kMask = kSize - 1;
    inline void push (float v) noexcept { const uint32_t w = wIdx.load (std::memory_order_relaxed); buf[w & kMask] = v; wIdx.store (w + 1, std::memory_order_release); }
    uint32_t writeIndex() const noexcept { return wIdx.load (std::memory_order_acquire); }
    float at (uint32_t i) const noexcept { return buf[i & kMask]; }
private:
    std::array<float, kSize> buf {};
    std::atomic<uint32_t> wIdx { 0 };
};

// Messfenster-Länge: ~200 Punkte pro Sekunde unabhängig von der Abtastrate
inline int scopeFrameLen (double fs) { return std::max (32, (int) std::lround (fs / 200.0)); }
constexpr double kScopeRate = 200.0;

inline float toDbF (double lin) { return lin > 1.0e-5 ? (float) (20.0 * std::log10 (lin)) : -100.0f; }

} // namespace km
