#pragma once
// KieseMusic Vocal Push – "NICHT DRÜCKEN" (Rülps-Gadget)
// Erkennt mit Lookahead die nächsten Silben, misst Länge und Tonhöhe und ersetzt per Zufall (Intensität)
// einzelne Silben durch einen Rülpser gleicher Tonhöhe (±2 Halbtöne Toleranz, Round Robin) und gleicher Länge.
// Wird von KMCreative.h innerhalb von namespace km nach dem PitchTracker eingebunden (kein eigener Namespace).

//==============================================================================
// Sample-Bank (Format aus tools/make_burps.py: "KMBP", count, je: midi, gruppe, sr, len, rms, int16[len])
class BurpBank
{
public:
    struct Raw { int midi = 60, group = 1, sr = 44100; float rms = 0.2f; std::vector<int16_t> pcm; };
    struct Entry { int midi = 60, group = 1; float rms = 0.2f; std::vector<float> data; };

    bool parse (const void* blob, size_t size)
    {
        raw.clear();
        const auto* p = static_cast<const uint8_t*> (blob);
        if (p == nullptr || size < 8 || std::memcmp (p, "KMBP", 4) != 0) return false;
        uint32_t n; std::memcpy (&n, p + 4, 4);
        size_t o = 8;
        for (uint32_t i = 0; i < n; ++i)
        {
            if (o + 20 > size) return false;
            Raw r; int32_t v[4]; std::memcpy (v, p + o, 16); std::memcpy (&r.rms, p + o + 16, 4); o += 20;
            r.midi = v[0]; r.group = v[1]; r.sr = v[2];
            const size_t len = (size_t) std::max (0, v[3]);
            if (o + len * 2 > size) return false;
            r.pcm.resize (len); std::memcpy (r.pcm.data(), p + o, len * 2); o += len * 2;
            raw.push_back (std::move (r));
        }
        return ! raw.empty();
    }

    // auf die Plugin-Samplerate umrechnen (nicht im Audio-Thread aufrufen)
    void prepare (double fs)
    {
        entries.clear(); minMidi = 127; maxMidi = 0; maxLen = 0;
        for (const auto& r : raw)
        {
            Entry e; e.midi = r.midi; e.group = r.group; e.rms = std::max (0.01f, r.rms);
            const double step = r.sr / fs;
            const size_t n = (size_t) std::floor ((r.pcm.size() - 1) / step);
            e.data.resize (n);
            for (size_t i = 0; i < n; ++i)
            {
                const double x = i * step; const size_t k = (size_t) x; const double f = x - (double) k;
                const double a = r.pcm[k] / 32768.0, b = r.pcm[std::min (k + 1, r.pcm.size() - 1)] / 32768.0;
                e.data[i] = (float) (a + f * (b - a));
            }
            minMidi = std::min (minMidi, e.midi); maxMidi = std::max (maxMidi, e.midi); maxLen = std::max (maxLen, n);
            entries.push_back (std::move (e));
        }
    }
    bool empty() const { return entries.empty(); }

    std::vector<Raw> raw;
    std::vector<Entry> entries;
    int minMidi = 127, maxMidi = 0;
    size_t maxLen = 0;
};

//==============================================================================
class BurpReplacer
{
public:
    static constexpr double kMaxSeg = 1.2;           // längste Silbe, die ersetzt wird (s)
    static constexpr int kSlots = 16;

    void setBank (const BurpBank* b) { bank = b; }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        trk.prepare (fs);
        for (auto& s : slots) s.buf.assign ((size_t) ((kMaxSeg + 0.05) * fs) + 64, 0.0f);
        const size_t H = (size_t) (std::ceil (4.0 * fs / kBlock)) + 4;
        pitchHist.assign (H, -1.0f); eHist.assign (H, -120.0f); sHist.assign (H, -120.0f); dHist.assign (H, -120.0f); qHist.assign (H, 0.0f);
        trkBlocks = (trk.lookaheadSamples() + kBlock - 1) / kBlock;
        fAtt = timeCoef (1.0, fs); fRel = timeCoef (30.0, fs); sRel = timeCoef (300.0, fs); dRel = timeCoef (12.0, fs);
        endHold = (int) (0.03 * fs); minLen = (int) (0.06 * fs); maxSegN = (int) (kMaxSeg * fs);
        grain = (int) (0.06 * fs); ghop = grain / 4;
        xfOut = 0.008 * fs; xfIn = 0.025 * fs;
        reset();
    }
    void reset()
    {
        trk.reset(); for (auto& s : slots) s.state = Free;
        std::fill (pitchHist.begin(), pitchHist.end(), -1.0f);
        envF = envS = envD = 0; blkSq = 0; inSeg = false; credit = 0.5; lastPitch = -1; vg = 1;
        std::fill (eHist.begin(), eHist.end(), -120.0f); std::fill (sHist.begin(), sHist.end(), -120.0f);
        std::fill (dHist.begin(), dHist.end(), -120.0f); std::fill (qHist.begin(), qHist.end(), 0.0f);
        for (auto& u : recent) u = -1;
    }

    // benötigter Vorlauf (Samples): Silbe + Tonhöhenentscheidung + Rendern
    int lookaheadSamples() const { return (int) ((kMaxSeg + 0.15) * fs) + trk.lookaheadSamples(); }

    // t: Sample-Zähler, xNow: unverzögerter Eingang, L: aktueller Vorlauf der Kette (>= lookaheadSamples)
    // Rückgabe: Rülps-Signal (mono); voiceGain: Faktor für die (verzögerte) Hauptstimme
    inline double process (long long t, double xNow, int L, bool on, double intensity, double& voiceGain)
    {
        voiceGain = 1.0;
        if (bank == nullptr || bank->empty()) return 0.0;
        if (on && L >= lookaheadSamples()) analyse (t, xNow, intensity);
        else if (inSeg) inSeg = false;

        // Entscheidungen und Rendern im Hintergrund
        for (auto& s : slots)
        {
            if (s.state == Waiting) decide (s, intensity);
            if (s.state == Rendering) render (s, 48);
        }

        // Wiedergabe auf der um L verzögerten Zeitachse
        const long long to = t - L;
        double y = 0, g = 1.0;
        for (auto& s : slots)
        {
            if (s.state != Rendering && s.state != Ready && s.state != Playing) continue;
            const long long rel = to - s.start;
            if (rel < -(long long) xfOut) continue;
            if (s.state == Ready && rel >= -(long long) xfOut) s.state = Playing;
            if (s.state != Playing) continue;
            // Stimme raus (8 ms vor Silbenbeginn), am Silbenende wieder rein (15 ms)
            // Rülpser kürzer als die Silbe: direkt danach singt die Originalstimme weiter (Rest der Silbe)
            const double back = std::max (0.0, s.outLen - 0.4 * xfIn);
            double vgS = 1.0;
            if (rel < 0) vgS = 0.5 + 0.5 * std::cos (kPi * (rel + xfOut) / xfOut);
            else if (rel < back) vgS = 0.0;
            else vgS = 0.5 - 0.5 * std::cos (kPi * std::min (1.0, (rel - back) / xfIn));
            g = std::min (g, vgS);
            if (rel >= 0 && rel < s.outLen) y += s.buf[(size_t) rel] * s.gain;
            if (rel >= (long long) (back + xfIn) && rel >= s.outLen) s.state = Free;
        }
        // 100 %: nur noch Rülpser, die Stimme bleibt komplett weg
        fullMute += (intensity >= 0.999 && on ? 1.0 : -1.0) / (0.02 * fs);
        fullMute = std::clamp (fullMute, 0.0, 1.0);
        g *= 1.0 - fullMute;
        vg = g; voiceGain = g;
        level += 0.001 * (std::abs (y) - level);
        return y;
    }

    double level = 0;

private:
    enum State { Free, Waiting, Rendering, Ready, Playing };
    struct Slot
    {
        State state = Free;
        long long start = 0, decideAt = 0;
        int segLen = 0, outLen = 0, rendered = 0, entry = -1, attackN = 0;
        double sumSq = 0, gain = 1, speed = 1, stretch = 1, natLen = 0;
        std::vector<float> buf;
    };
    static constexpr int kBlock = 64;

    // Silben-Segmentierung blockweise (64 Samples), um die Tracker-Verzögerung versetzt, damit Pegel UND Tonhöhe
    // für denselben Zeitpunkt vorliegen: neue Silbe bei Pegel-Einbruch + Wiederanstieg (Konsonant) oder Tonwechsel
    void analyse (long long t, double xNow, double intensity)
    {
        trk.push (xNow);
        const double s = std::abs (xNow);
        envF += (s > envF ? fAtt : fRel) * (s - envF);
        envS += (s > envS ? fAtt * 0.05 : sRel) * (s - envS);
        envD += (s > envD ? fAtt : dRel) * (s - envD);
        blkSq += xNow * xNow;
        if (((t + 1) % kBlock) != 0) return;

        const long long bNow = (t + 1) / kBlock - 1;
        const size_t H = pitchHist.size();
        const size_t iNow = (size_t) (bNow % (long long) H);
        eHist[iNow] = (float) gainToDb (envF); sHist[iNow] = (float) gainToDb (envS); dHist[iNow] = (float) gainToDb (envD);
        qHist[iNow] = (float) (blkSq / kBlock); blkSq = 0;
        // Tonhöhe gehört zur Eingangszeit t - Trackerlatenz
        const long long bp = bNow - trkBlocks;
        if (bp >= 0) pitchHist[(size_t) (bp % (long long) H)] = trk.voiced ? (float) (69.0 + 12.0 * std::log2 (trk.f0 / 440.0)) : -1.0f;
        if (bp >= 0) segStep (bp, intensity);
    }

    void segStep (long long b, double intensity)
    {
        const size_t H = pitchHist.size(), i = (size_t) (b % (long long) H);
        const double e = eHist[i], sl = sHist[i], d = dHist[i]; const float m = pitchHist[i];
        if (! inSeg)
        {
            // Einsatz: deutlich über dem Langzeitpegel ODER über dem Minimum seit der letzten Silbe (kurze Pausen)
            floorMin = std::min (floorMin, d);
            if (e > -42.0 && (e - sl > 6.0 || d > floorMin + 10.0)) { openSeg (b); lm = d; }
            return;
        }
        segSum += qHist[i] * kBlock;
        segPk = std::max (segPk, d);
        lm = std::max (d, lm - 0.1);                        // lokales Maximum, ~75 dB/s Abfall
        const long long lenB = b - segBlock;
        const double blkSec = kBlock / fs;

        // Ende: deutlich unter dem Silbenpeak
        if (d < std::max (-48.0, segPk - 20.0)) { if (belowB < 0) belowB = b; }
        else belowB = -1;
        if (belowB >= 0 && (b - belowB) * blkSec >= 0.03) { closeSeg (belowB, intensity); return; }

        // Konsonant: Einbruch >= 4 dB unter lokalem Maximum, dann Anstieg >= 3 dB
        if (d < lm - 4.0) { if (d < dipMin) { dipMin = d; dipB = b; } }
        if (dipB >= 0 && d > dipMin + 3.0 && (dipB - segBlock) * blkSec >= 0.12)
        { const long long sp = dipB; closeSeg (sp, intensity); openSeg (sp); lm = d; return; }
        if (dipB >= 0 && d >= lm - 1.0) { dipB = -1; dipMin = 1000; }  // Einbruch war zu flach

        // Tonwechsel: >= 1,5 Halbtöne für >= 30 ms
        if (m > 0)
        {
            if (note < 0) note = m;
            else if (std::abs (m - note) >= 1.5)
            {
                if (devB < 0) devB = b;
                if ((b - devB) * blkSec >= 0.03 && (devB - segBlock) * blkSec >= 0.15)
                { const long long sp = devB; closeSeg (sp, intensity); openSeg (sp); note = m; lm = d; return; }
            }
            else { devB = -1; note += 0.05 * (m - note); }
        }
        if (lenB * blkSec >= kMaxSeg) { closeSeg (b, intensity); openSeg (b); lm = d; }
    }

    void openSeg (long long b0)
    {
        inSeg = true; segBlock = b0; segSum = 0; segPk = -120; belowB = -1; dipMin = 1000; dipB = -1; devB = -1; note = -1;
    }

    void closeSeg (long long bEnd, double)
    {
        inSeg = false; floorMin = 1000;
        const long long start = segBlock * kBlock;
        const int len = (int) ((bEnd - segBlock) * kBlock);
#ifdef KM_BURP_DEBUG
        std::printf ("seg %.3f + %.3f\n", start / fs, len / fs);
#endif
        if (len < minLen) return;
        for (auto& s : slots)
            if (s.state == Free)
            {
                s.state = Waiting; s.start = start; s.segLen = std::min (len, maxSegN);
                s.sumSq = segSum / std::max (1, len);
                s.decideAt = 0;                                // sofort entscheiden (Tonhöhe liegt schon vor)
                return;
            }
    }

    // Note der GANZEN Silbe: energiegewichtetes Halbton-Histogramm über den Kern der Silbe (Einschwingen/Ausklang
    // weggelassen) – Vibrato, Schleifer und kurze Ausreißer entscheiden nicht mehr über den Ton
    double segmentPitch (const Slot& s) const
    {
        std::array<double, 128> w {}, off {};
        const long long b0 = (s.start + (long long) (0.15 * s.segLen)) / kBlock, b1 = (s.start + (long long) (0.9 * s.segLen)) / kBlock;
        int voiced = 0, total = 0;
        const size_t H = pitchHist.size();
        for (long long b = b0; b <= b1; ++b)
        {
            ++total;
            const size_t i = (size_t) (b % (long long) H);
            const float m = pitchHist[i];
            if (m <= 0) continue;
            ++voiced;
            const int n = std::clamp ((int) std::lround (m), 0, 127);
            const double e = std::sqrt (std::max (1e-12, (double) qHist[i]));
            w[(size_t) n] += e; off[(size_t) n] += e * (m - n);
        }
        if (voiced < std::max (3, total / 4)) return -1.0;
        // Nachbar-Halbtöne mitzählen (Vibrato um die Note herum)
        int best = 0; double bw = -1;
        for (int n = 1; n < 127; ++n)
        {
            const double v = w[(size_t) n] + 0.5 * (w[(size_t) n - 1] + w[(size_t) n + 1]);
            if (v > bw) { bw = v; best = n; }
        }
        return best + (w[(size_t) best] > 0 ? off[(size_t) best] / w[(size_t) best] : 0.0);
    }

    void decide (Slot& s, double intensity)
    {
        const double secs = s.segLen / fs;
        double p = intensity >= 0.999 ? 1.0 : std::pow (std::clamp (intensity, 0.0, 1.0), 1.15);
        if (secs < 0.1 && intensity < 0.9) p *= 0.3;                     // sehr kurze Silben (Konsonanten) eher auslassen
        // gleichmäßig verteilt, aber nicht vorhersehbar: Guthaben + Zufall
        credit += p;
        const bool take = intensity >= 0.999 || (p > 0.0 && credit + (rng.uni() - 0.5) * 0.7 >= 1.0);
        if (! take) { s.state = Free; credit = std::min (credit, 1.5); return; }
        credit = std::max (0.0, credit - 1.0);

        double target = segmentPitch (s);
        if (target > 0) lastPitch = target;
        else if (lastPitch > 0) target = lastPitch;
        else target = 0.5 * (bank->minMidi + bank->maxMidi);
        // außerhalb des Sample-Bereichs: in die passende Oktave falten
        while (target > bank->maxMidi + 2.5) target -= 12.0;
        while (target < bank->minMidi - 2.5) target += 12.0;

        int best = -1; double bestScore = 1e9;
        for (int i = 0; i < (int) bank->entries.size(); ++i)
        {
            const auto& e = bank->entries[(size_t) i];
            const double d = target - e.midi;
            if (std::abs (d) > 2.5) continue;
            const double nat = e.data.size() / std::pow (2.0, d / 12.0);
            double sc = std::abs (d) * 0.6 + rng.uni() * 0.9;
            // Originallänge bevorzugen, die zur Silbe passt: zu lang = wird abgeschnitten, zu kurz = Stille danach
            sc += nat > s.segLen ? std::min (1.5, 1.2 * (nat / s.segLen - 1.0)) : 0.8 * (1.0 - nat / s.segLen);
            for (int u : recent) if (u == i) sc += 1.6;               // Round Robin
            if (sc < bestScore) { bestScore = sc; best = i; }
        }
        if (best < 0) { s.state = Free; return; }
        for (int k = (int) recent.size() - 1; k > 0; --k) recent[(size_t) k] = recent[(size_t) k - 1];
        recent[0] = best;

        const auto& e = bank->entries[(size_t) best];
        s.entry = best;
        s.speed = std::pow (2.0, (target - e.midi) / 12.0);
        s.natLen = e.data.size() / s.speed;
        s.attackN = 0; s.stretch = 1.0;                                 // kein Stretching: Original-Rülpser
        // länger als die Note -> sauber abgeschnitten, mit kurzer Pause vor der nächsten Silbe
        const double gapN = 0.04 * fs;
        s.outLen = (int) (s.natLen >= s.segLen - gapN ? std::max (0.5 * s.segLen, s.segLen - gapN) : s.natLen);
        s.outLen = std::min (s.outLen, (int) s.buf.size());
        // Lautstärke an die Stimme anpassen
        const double vocRms = std::sqrt (std::max (1e-12, s.sumSq));
        s.gain = std::clamp (vocRms / e.rms * 1.15, 0.05, 3.0);
        s.rendered = 0; s.state = Rendering;
#ifdef KM_BURP_DEBUG
        std::printf ("  -> burp %d (midi %d gr %d) target %.1f speed %.3f stretch %.2f seg %.3f out %.3f gain %.2f\n", best, e.midi, e.group, target, s.speed, s.stretch, s.segLen / fs, s.outLen / fs, s.gain);
#endif
    }

    // Quellposition (Sample im Rülpser) für Ausgabezeit j: Anschlag unverändert, Rest gestreckt
    inline double srcPos (const Slot& s, double j) const
    {
        const double nat = j <= s.attackN ? j : s.attackN + (j - s.attackN) / s.stretch;
        return nat * s.speed;
    }

    void render (Slot& s, int count)
    {
        const auto& d = bank->entries[(size_t) s.entry].data;
        const int N = (int) d.size();
        auto rd = [&] (double x) -> double
        {
            if (x < 0 || x >= N - 1) return 0.0;
            const int k = (int) x; const double f = x - k;
            return d[(size_t) k] + f * (d[(size_t) k + 1] - d[(size_t) k]);
        };
        const bool plain = s.stretch <= 1.0001;
        for (int c = 0; c < count && s.rendered < s.outLen; ++c, ++s.rendered)
        {
            const int j = s.rendered;
            double y;
            if (plain) y = rd (j * s.speed);
            else
            {
                // Granular-Streckung: 60-ms-Körner, 4-fach überlappend, jedes Korn liest mit Originaltempo
                double acc = 0, ws = 0;
                const int k1 = j / ghop, k0 = std::max (0, (j - grain) / ghop + 1);
                for (int k = k0; k <= k1; ++k)
                {
                    const int i = j - k * ghop;
                    if (i < 0 || i >= grain) continue;
                    const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (i + 0.5) / grain);
                    const double c0 = srcPos (s, k * ghop + grain * 0.5);
                    acc += w * rd (c0 + (i - grain * 0.5) * s.speed); ws += w;
                }
                y = ws > 1e-3 ? acc / std::max (ws, 0.5) : 0.0;
            }
            // sauberes Ende genau auf Silbenlänge
            const int fo = (int) (0.025 * fs);
            if (s.outLen < (int) (s.natLen - 1) && j > s.outLen - fo) y *= std::max (0.0, (double) (s.outLen - j) / fo);
            if (j < (int) (0.002 * fs)) y *= j / (0.002 * fs);
            s.buf[(size_t) j] = (float) y;
        }
        if (s.rendered >= s.outLen) s.state = Ready;
    }

    double fs = 48000, envF = 0, envS = 0, envD = 0, fAtt = 0, fRel = 0, sRel = 0, dRel = 0, segSum = 0, segPk = -120, dipMin = 0, credit = 0.5, lastPitch = -1, vg = 1;
    double fullMute = 0, xfOut = 384, xfIn = 720, blkSq = 0, lm = -120, note = -1, floorMin = 1000;
    long long segBlock = 0, belowB = -1, dipB = -1, devB = -1;
    int trkBlocks = 32;
    std::vector<float> eHist, sHist, dHist, qHist;
    int endHold = 1440, minLen = 2880, maxSegN = 57600, grain = 2880, ghop = 720;
    bool inSeg = false;
    const BurpBank* bank = nullptr;
    PitchTracker trk;
    std::vector<float> pitchHist;
    std::array<Slot, kSlots> slots;
    std::array<int, 4> recent { -1, -1, -1, -1 };
    Noise rng { 4242u };
};


//==============================================================================
// Eigene Stufe GANZ VORNE in der Kette: die Rülpser laufen danach durch Kompressor, Color, Creative, Delay und Hall
class BurpStage
{
public:
    void setBank (const BurpBank* b) { bank = b; rep.setBank (b); }
    void prepare (double sampleRate)
    {
        fs = sampleRate; rep.prepare (fs);
        need = rep.lookaheadSamples();
        for (auto& l : look) l.prepare (need + 16);
        reset();
    }
    void reset() { rep.reset(); for (auto& l : look) l.reset(); t = 0; L = 0; }
    int latencySamples() const { return L; }
    double level() const { return rep.level; }

    void process (float* const* ch, int numCh, int n, bool on, double amount)
    {
        const bool active = on && bank != nullptr && ! bank->empty();
        const int want = active ? need : 0;
        if (want != L) { L = want; for (auto& l : look) l.reset(); rep.reset(); }
        if (L == 0) return;
        for (int i = 0; i < n; ++i)
        {
            const double l = ch[0][i], r = numCh > 1 ? ch[1][i] : l;
            look[0].push (l); look[1].push (r);
            double vg = 1.0;
            const double y = rep.process (t, numCh > 1 ? 0.5 * (l + r) : l, L, true, amount, vg);
            ch[0][i] = (float) (look[0].readInt (L) * vg + y);
            if (numCh > 1) ch[1][i] = (float) (look[1].readInt (L) * vg + y);
            ++t;
        }
    }
private:
    double fs = 48000;
    int need = 0, L = 0;
    long long t = 0;
    const BurpBank* bank = nullptr;
    BurpReplacer rep;
    std::array<DelayLine, 2> look;
};
