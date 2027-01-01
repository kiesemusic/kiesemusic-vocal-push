#pragma once
// Chord Detector – Songtext: hört die Aufnahme mit Whisper ab (läuft nur auf diesem Rechner) und liefert Wörter mit Zeiten.
// Die Sprachmodelle liegen im selben Ordner wie beim Vocal Architect: Wer dort schon eins geladen hat, braucht hier nichts mehr zu laden.
#include <JuceHeader.h>
#include <functional>
#include <string>
#include <vector>

struct whisper_context;
namespace kmcd
{
    struct LyricWord { double a = 0, b = 0; std::string text; };        // Sekunden in der Aufnahme

    namespace lyrics
    {
        struct Model { const char* file; int mb; const char* sha; int heads; };
        const Model& model (int i);                                     // 0 = genau, 1 = schnell
        juce::File modelFile (int i);
        int bestModel();                                                // vorhandenes Modell, -1 = keins da

        std::vector<float> to16k (const std::vector<std::vector<float>>& audio, long long n, double sr);     // Mitte, 16 kHz
        // Lautstärke der Stimme: 250 bis 3400 Hz, Mitte minus Seiten, ein Wert je 50 ms, 255 = laut. Nur für die Mundbewegung im Session Director, die Texterkennung benutzt es nicht
        std::vector<uint8_t> singCurve (const std::vector<std::vector<float>>& audio, long long n, double sr);
        struct Span { int a = 0, b = 0; float level = -120; };          // Abtastwerte bei 16 kHz
        std::vector<Span> windows (const std::vector<float>& x);        // Stücke bis 28 s, geschnitten an ruhigen Stellen, Stille fehlt
        juce::uint64 fingerprint (const std::vector<std::vector<float>>& audio, long long n, double sr);
        juce::File cacheFile (juce::uint64 fp, const juce::String& lang, int model);
        bool loadCache (const juce::File&, std::vector<LyricWord>&, juce::String& lang);
        void saveCache (const juce::File&, const std::vector<LyricWord>&, const juce::String& lang);

        struct Piece { std::string text; double t = 0; float p = 1; }; // ein führendes Leerzeichen beginnt ein neues Wort
        std::vector<LyricWord> makeWords (const std::vector<Piece>&, double from, double to);
        bool invented (const std::string& segment, float meanP, float noSpeech);      // typische Erfindungen in Stellen ohne Gesang
    }

    // Ein Durchgang. Alles in einem eigenen Thread aufrufen, quit() wird sehr oft gefragt.
    class LyricEar
    {
    public:
        ~LyricEar() { close(); }
        void close();
        bool fetch (int model, std::function<bool()> quit, std::function<void (float)> progress, juce::String& error);     // lädt das Modell aus dem Netz und prüft es
        // lang: "auto", "de", "en" … · words bekommt nach jedem Stück den ganzen bisherigen Text
        bool hear (const std::vector<float>& x16, int model, juce::String& lang, std::function<bool()> quit,
                   std::function<void (float)> progress, std::function<void (const std::vector<LyricWord>&)> words, juce::String& error,
                   std::function<void (int stage, float secondsLeft)> stage = {});       // stage 0 = Sprache bestimmen, 1 = Zuhören; secondsLeft < 0 = noch unbekannt
    private:
        ::whisper_context* ctx = nullptr; int ctxModel = -1;
        bool open (int model, juce::String& error);
        juce::String vote (const std::vector<float>&, const std::vector<lyrics::Span>&, int threads);
    };
}
