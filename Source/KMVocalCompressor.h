// KieseMusic Vocal Push – DSP-Kern
// Eigenständiger Vocal-Kompressor (FET-artiger Charakter) mit:
//   PUSH  – Kompressionsintensität 0..100 % (Threshold/Ratio/Attack intern gekoppelt)
//   GAIN  – Make-up-Gain mit gekoppelter Sättigungsstufe
//   BODY  – Low-Shelf nach der Kompression (Bassbereich)
//   MIX   – Parallelkompression (Dry/Wet)
//   LOFI  – Telefon-/Bandpass-Charakter im Wet-Signal
// Sidechain mit festem Hochpass (tiefe Frequenzen triggern die Kompression kaum).
//
// Bewusst frei von JUCE, damit der Kern separat getestet werden kann.

#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace km
{

constexpr double kPi = 3.14159265358979323846;

inline double dbToGain (double db)  { return std::pow (10.0, db / 20.0); }
inline double gainToDb (double g)   { return 20.0 * std::log10 (std::max (g, 1.0e-6)); }

//==============================================================================
// Biquad (RBJ Cookbook, Transposed Direct Form II), bis zu 2 Kanäle
class Biquad
{
public:
    static constexpr int kMaxCh = 2;

    void setHighPass (double fs, double f, double q)  { calc (fs, f, q, 0.0, Type::HP); }
    void setLowPass  (double fs, double f, double q)  { calc (fs, f, q, 0.0, Type::LP); }
    void setLowShelf (double fs, double f, double gainDb) { calc (fs, f, 0.7071, gainDb, Type::LS); }

    void reset() { for (auto& s : z) s = { 0.0, 0.0 }; }

    inline double process (double x, int ch)
    {
        auto& s = z[(size_t) ch];
        const double y = b0 * x + s[0];
        s[0] = b1 * x - a1 * y + s[1];
        s[1] = b2 * x - a2 * y;
        return y;
    }

private:
    enum class Type { HP, LP, LS };

    void calc (double fs, double f, double q, double gainDb, Type t)
    {
        f = std::clamp (f, 10.0, 0.45 * fs);
        const double w0 = 2.0 * kPi * f / fs;
        const double cw = std::cos (w0), sw = std::sin (w0);
        double nb0, nb1, nb2, na0, na1, na2;

        if (t == Type::LS)
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            const double alpha = sw / 2.0 * std::sqrt (2.0); // Shelf-Slope S = 1
            const double sA = 2.0 * std::sqrt (A) * alpha;
            nb0 =        A * ((A + 1) - (A - 1) * cw + sA);
            nb1 =  2.0 * A * ((A - 1) - (A + 1) * cw);
            nb2 =        A * ((A + 1) - (A - 1) * cw - sA);
            na0 =             (A + 1) + (A - 1) * cw + sA;
            na1 = -2.0 *     ((A - 1) + (A + 1) * cw);
            na2 =             (A + 1) + (A - 1) * cw - sA;
        }
        else
        {
            const double alpha = sw / (2.0 * q);
            if (t == Type::HP) { nb0 = (1 + cw) / 2; nb1 = -(1 + cw); nb2 = (1 + cw) / 2; }
            else               { nb0 = (1 - cw) / 2; nb1 =  (1 - cw); nb2 = (1 - cw) / 2; }
            na0 = 1 + alpha; na1 = -2 * cw; na2 = 1 - alpha;
        }

        b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0;
        a1 = na1 / na0; a2 = na2 / na0;
    }

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<std::array<double, 2>, kMaxCh> z {};
};

//==============================================================================
class VocalCompressor
{
public:
    struct Params
    {
        float push   = 0.5f;  // 0..1
        float gainDb = 0.0f;  // -12..+24 dB
        float body   = 0.0f;  // 0..1
        float mix    = 1.0f;  // 0..1
        bool  lofi   = false;
    };

    void prepare (double sampleRate)
    {
        fs = sampleRate;

        scHP1.setHighPass (fs, 150.0, 0.7071);   // Sidechain-Hochpass, 24 dB/Okt.
        scHP2.setHighPass (fs, 150.0, 0.7071);
        loHP1.setHighPass (fs, 400.0, 0.7071);   // LOFI-Bandpass
        loHP2.setHighPass (fs, 400.0, 0.7071);
        loLP1.setLowPass  (fs, 3200.0, 0.7071);
        loLP2.setLowPass  (fs, 3200.0, 0.7071);
        dcBlock.setHighPass (fs, 12.0, 0.7071);  // gegen DC aus der asymmetrischen Sättigung
        updateBody (target.body);

        smoothCoef = 1.0 - std::exp (-1.0 / (0.02 * fs));  // 20 ms Parameter-Glättung
        avgCoef    = 1.0 - std::exp (-1.0 / (1.0  * fs));  // 1 s für programmabhängiges Release

        snapSmoothers();
        reset();
    }

    void reset()
    {
        for (auto* b : { &scHP1, &scHP2, &loHP1, &loHP2, &loLP1, &loLP2, &bodyShelf, &dcBlock })
            b->reset();
        envDb = 0.0;
        avgGrDb = 0.0;
        lastBlockGrDb = 0.0f;
    }

    void setParams (const Params& p) { target = p; }

    // Gain Reduction des letzten Blocks in dB (positiver Wert) – für die Anzeige
    float getGainReductionDb() const { return lastBlockGrDb; }

    // Statische Kennlinie (für Tests/Anzeige): Gain Reduction in dB (<= 0) bei Pegel x dBFS
    static double staticGain (double xDb, double push)
    {
        const double T = thresholdFor (push), R = ratioFor (push), W = kKneeDb;
        const double d = xDb - T;
        double y;
        if (2.0 * d < -W)                 y = xDb;
        else if (2.0 * std::abs (d) <= W) y = xDb + (1.0 / R - 1.0) * (d + W / 2.0) * (d + W / 2.0) / (2.0 * W);
        else                              y = T + d / R;
        return y - xDb;
    }

    void process (float* const* channels, int numChannels, int numSamples)
    {
        numChannels = std::min (numChannels, Biquad::kMaxCh);
        if (std::abs (target.body - bodyApplied) > 0.0005f)
            updateBody (target.body);

        double blockMaxGr = 0.0;

        for (int i = 0; i < numSamples; ++i)
        {
            // --- Parameter glätten
            push   += smoothCoef * (target.push - push);
            gainDb += smoothCoef * (target.gainDb - gainDb);
            mix    += smoothCoef * (target.mix - mix);
            lofi   += smoothCoef * ((target.lofi ? 1.0 : 0.0) - lofi);

            // --- Sidechain: Hochpass, Stereo-gelinkt (Maximum)
            double sc = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const double s = scHP2.process (scHP1.process (channels[ch][i], ch), ch);
                sc = std::max (sc, std::abs (s));
            }

            // --- Gain-Computer + programmabhängige Zeitkonstanten (dB-Domäne)
            const double targetGr = staticGain (gainToDb (sc), push);  // <= 0

            const double attackMs  = 3.0 - 2.5 * push;                        // 3 ms .. 0.5 ms
            const double relFastMs = 90.0 - 40.0 * push;                      // 90 .. 50 ms
            const double relSlowMs = 650.0;
            const double depth     = std::clamp (-avgGrDb / 12.0, 0.0, 1.0);  // lange/tiefe Kompression -> langsamer
            const double releaseMs = relFastMs + (relSlowMs - relFastMs) * depth;

            const double coef = (targetGr < envDb) ? timeCoef (attackMs) : timeCoef (releaseMs);
            envDb += coef * (targetGr - envDb);
            avgGrDb += avgCoef * (envDb - avgGrDb);
            blockMaxGr = std::min (blockMaxGr, envDb);

            // --- Make-up: Auto-Anteil (damit PUSH nicht nur leiser macht) + GAIN
            const double autoMakeup = -0.6 * staticGain (-12.0, push);
            const double makeup     = dbToGain (envDb + autoMakeup + gainDb);

            const double drive  = std::clamp (gainDb / 24.0, 0.0, 1.0);
            const double satAmt = 0.35 + 0.65 * drive;
            const double asym   = 0.10 + 0.15 * drive;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const double dry = channels[ch][i];
                double wet = dry * makeup;

                // LOFI (überblendet, klickfrei)
                const double lo = loLP2.process (loLP1.process (loHP2.process (loHP1.process (wet, ch), ch), ch), ch) * 1.6;
                wet += lofi * (lo - wet);

                // Sättigung: weich, leicht asymmetrisch (2. + 3. Harmonische)
                const double sat = std::tanh (wet + asym * wet * wet);
                wet += satAmt * (sat - wet);
                wet = dcBlock.process (wet, ch);

                // BODY
                wet = bodyShelf.process (wet, ch);

                channels[ch][i] = (float) (dry + mix * (wet - dry));
            }
        }

        lastBlockGrDb = (float) -blockMaxGr;
    }

    static constexpr double kKneeDb = 8.0;
    static double thresholdFor (double push) { return -6.0 - 30.0 * push; }  // -6 .. -36 dBFS
    static double ratioFor     (double push) { return 1.0 + 11.0 * push; }   // 1:1 .. 12:1

private:
    double timeCoef (double ms) const { return 1.0 - std::exp (-1.0 / (0.001 * ms * fs)); }

    void updateBody (float b)
    {
        bodyShelf.setLowShelf (fs, 120.0, 9.0 * b);  // bis +9 dB @ 120 Hz
        bodyApplied = b;
    }

    void snapSmoothers()
    {
        push = target.push; gainDb = target.gainDb; mix = target.mix;
        lofi = target.lofi ? 1.0 : 0.0;
    }

    double fs = 48000.0;
    Params target;
    double push = 0.5, gainDb = 0.0, mix = 1.0, lofi = 0.0;
    float  bodyApplied = -1.0f;
    double smoothCoef = 0.001, avgCoef = 0.00002;
    double envDb = 0.0, avgGrDb = 0.0;
    float  lastBlockGrDb = 0.0f;

    Biquad scHP1, scHP2, loHP1, loHP2, loLP1, loLP2, bodyShelf, dcBlock;
};

} // namespace km
