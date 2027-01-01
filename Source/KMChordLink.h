#pragma once
// Verbindung "Chord Detector" -> "KieseMusic Vocal Push"
// Der Chord Detector legt die erkannte Akkord-Folge (in Projektzeit, Sekunden) als kleine Datei ab,
// das große Plugin liest sie im BEAT-Modus und berechnet damit die Harmonien über ARA im Hintergrund.
#include <JuceHeader.h>
#include <vector>

namespace kmchord
{
    struct Segment { double start = 0, end = 0; int chord = -1; bool manual = false; uint8_t quality = 0; };   // chord = root*2 + moll · manual: vom Nutzer korrigiert (nicht gespeichert) · quality: Akkordart (km::chords::full::Quality, 0/1 = Dreiklang)

    // Songteil (Projektzeit): name z. B. "Chorus 2" ("" = unsicher), kind z. B. "Chorus", letter = Familie (gleich = gleicher Teil)
    struct PartSeg { double start = 0, end = 0; juce::String name, kind, letter; float conf = 0.5f; };

    // erkanntes Wort des Songtexts (Projektzeit)
    struct Word { double start = 0, end = 0; juce::String text; };

    struct Timeline
    {
        juce::int64 stamp = 0;              // ändert sich bei jeder neuen Version
        int state = 0;                      // 0 = keine Spur, 1 = analysiert gerade, 2 = fertig
        float progress = 0;
        juce::String trackName;
        std::vector<Segment> segs;
        std::vector<PartSeg> parts;         // Songteile (Intro, Verse, Chorus …) – für Session Director u. a.
        std::vector<Word> words;            // Songtext – für Session Director. Gehört nicht zu contentHash und stamp: neuer Text rechnet keine Harmonien neu
        int textState = 0;                  // 0 = aus / nichts da, 1 = hört gerade zu, 2 = fertig, 3 = Sprachmodell fehlt, 4 = Fehler
        float textProgress = 0;
        juce::String language;              // "de", "en" …
        // Lautstärke der Stimme ab voiceStart, ein Wert je voiceStep Sekunden, 0 bis 255. Nur damit die Figur im Session Director mitsingt
        double voiceStart = 0, voiceStep = 0.05; std::vector<uint8_t> voice;

        int at (double t) const
        {
            // binäre Suche (Segmente sind sortiert und überlappen nicht)
            size_t lo = 0, hi = segs.size();
            while (lo < hi) { const size_t mid = (lo + hi) / 2; if (segs[mid].end <= t) lo = mid + 1; else hi = mid; }
            return lo < segs.size() && segs[lo].start <= t ? segs[lo].chord : -1;
        }
        bool empty() const { return segs.empty(); }
        uint64_t contentHash() const
        {
            juce::String k; k << "seg" << (int) segs.size();
            for (auto& s : segs) k << "|" << juce::roundToInt (s.start * 100.0) << ":" << juce::roundToInt (s.end * 100.0) << ":" << s.chord;
            return (uint64_t) k.hashCode64();
        }
    };

    inline juce::File linkFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("KieseMusic").getChildFile ("VocalPush_Akkorde.bin");
    }

    inline bool write (const Timeline& tl)
    {
        auto f = linkFile();
        f.getParentDirectory().createDirectory();
        juce::MemoryOutputStream mo;
        mo.writeInt (0x4B4D4348);           // "KMCH"
        mo.writeInt (1);
        mo.writeInt64 (tl.stamp);
        mo.writeInt (tl.state);
        mo.writeFloat (tl.progress);
        mo.writeString (tl.trackName);
        mo.writeInt ((int) tl.segs.size());
        for (auto& s : tl.segs) { mo.writeDouble (s.start); mo.writeDouble (s.end); mo.writeShort ((short) s.chord); }
        mo.writeInt (0x4B4D5131);           // "KMQ1": Akkordarten (ältere Leser ignorieren den Rest der Datei)
        for (auto& s : tl.segs) mo.writeByte ((char) s.quality);
        mo.writeInt (0x4B4D5031);           // "KMP1": Songteile
        mo.writeInt ((int) tl.parts.size());
        for (auto& p : tl.parts) { mo.writeDouble (p.start); mo.writeDouble (p.end); mo.writeString (p.name); mo.writeString (p.kind); mo.writeString (p.letter); mo.writeFloat (p.conf); }
        mo.writeInt (0x4B4D5431);           // "KMT1": Songtext
        mo.writeInt (tl.textState); mo.writeFloat (tl.textProgress); mo.writeString (tl.language); mo.writeInt ((int) tl.words.size());
        for (auto& w : tl.words) { mo.writeDouble (w.start); mo.writeDouble (w.end); mo.writeString (w.text); }
        mo.writeInt (0x4B4D5631);           // "KMV1": Lautstärke der Stimme (ältere Leser ignorieren den Rest der Datei)
        mo.writeDouble (tl.voiceStart); mo.writeDouble (tl.voiceStep); mo.writeInt ((int) tl.voice.size()); if (! tl.voice.empty()) mo.write (tl.voice.data(), tl.voice.size());
        // Erst vollständig daneben schreiben, dann in einem Zug tauschen: kein Leser sieht je eine halbe oder fehlende Datei.
        // Liest gerade jemand, sperrt Windows den Tausch kurz. Dann gleich noch einmal.
        auto tmp = f.getSiblingFile (f.getFileName() + "." + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()) + ".tmp");
        if (! tmp.replaceWithData (mo.getData(), mo.getDataSize())) { tmp.deleteFile(); return false; }
        for (int i = 0; i < 20; ++i) { if (tmp.replaceFileIn (f)) return true; juce::Thread::sleep (10); }
        tmp.deleteFile(); return false;
    }

    inline bool read (Timeline& tl)
    {
        juce::MemoryBlock mb;
        if (! linkFile().loadFileAsData (mb) || mb.getSize() < 24) return false;
        juce::MemoryInputStream in (mb, false);
        if (in.readInt() != 0x4B4D4348 || in.readInt() != 1) return false;
        Timeline t;
        t.stamp = in.readInt64(); t.state = in.readInt(); t.progress = in.readFloat(); t.trackName = in.readString();
        const int n = in.readInt();
        if (n < 0 || n > 200000) return false;
        t.segs.resize ((size_t) n);
        for (auto& s : t.segs) { s.start = in.readDouble(); s.end = in.readDouble(); s.chord = in.readShort(); }
        if (in.getNumBytesRemaining() >= 4 + n && in.readInt() == 0x4B4D5131)
        {
            for (auto& s : t.segs) s.quality = (uint8_t) in.readByte();
            if (in.getNumBytesRemaining() >= 8 && in.readInt() == 0x4B4D5031)
            {
                const int np = in.readInt();
                if (np >= 0 && np < 10000)
                {
                    t.parts.resize ((size_t) np);
                    for (auto& p : t.parts) { p.start = in.readDouble(); p.end = in.readDouble(); p.name = in.readString(); p.kind = in.readString(); p.letter = in.readString(); p.conf = in.readFloat(); }
                    if (in.getNumBytesRemaining() >= 17 && in.readInt() == 0x4B4D5431)
                    {
                        t.textState = in.readInt(); t.textProgress = in.readFloat(); t.language = in.readString();
                        const int nw = in.readInt();
                        if (nw >= 0 && nw < 100000) for (int i = 0; i < nw && in.getNumBytesRemaining() >= 17; ++i) { Word w; w.start = in.readDouble(); w.end = in.readDouble(); w.text = in.readString(); t.words.push_back (w); }
                        if (in.getNumBytesRemaining() >= 24 && in.readInt() == 0x4B4D5631)
                        {
                            t.voiceStart = in.readDouble(); t.voiceStep = in.readDouble(); const int nv = in.readInt();
                            if (nv > 0 && nv <= in.getNumBytesRemaining() && nv < 2000000) { t.voice.resize ((size_t) nv); in.read (t.voice.data(), nv); }
                        }
                    }
                }
            }
        }
        tl = std::move (t);
        return true;
    }

    // mit Akkordart (Anzeige): z. B. "C7", "Am7", "G5", "Dsus4"
    inline juce::String chordName (int c, int quality)
    {
        static const char* suf[] = { "", "m", "5", "sus2", "sus4", "dim", "aug", "7", "maj7", "m7" };
        if (c < 0) return "-";
        static const char* nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int q = quality >= 2 && quality <= 9 ? quality : ((c & 1) ? 1 : 0);
        return juce::String (nn[(c / 2) % 12]) + suf[q];
    }

    inline juce::String chordName (int c)
    {
        if (c < 0) return "-";
        static const char* nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (nn[(c / 2) % 12]) + ((c & 1) ? "m" : "");
    }
}
