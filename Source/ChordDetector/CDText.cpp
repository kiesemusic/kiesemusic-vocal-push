#include "CDText.h"
#include "../KMLang.h"
#include <whisper.h>
#include <algorithm>
#include <atomic>
#include <cmath>
extern bool (*km_whisper_abort) (void*); extern void* km_whisper_abort_data;       // siehe cmake/WhisperAbbruch.cmake

namespace kmcd
{
using juce::String; using juce::File;
namespace lyrics
{
const Model& model (int i)
{
    static const Model m[2] = { { "ggml-large-v3-turbo-q5_0.bin", 574, "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2", WHISPER_AHEADS_LARGE_V3_TURBO },
                                { "ggml-small-q5_1.bin", 190, "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb", WHISPER_AHEADS_SMALL } };
    return m[juce::jlimit (0, 1, i)];
}
static File base() { return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("KieseMusic"); }
File modelFile (int i)
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("KM_VT_MODELS", {});
    return (env.isNotEmpty() ? File (env) : base().getChildFile ("VocalTune").getChildFile ("Sprachmodelle")).getChildFile (model (i).file);
}
int bestModel() { for (int i = 0; i < 2; ++i) if (modelFile (i).existsAsFile()) return i; return -1; }

std::vector<float> to16k (const std::vector<std::vector<float>>& audio, long long n, double sr)
{
    if (audio.empty() || n < 2 || sr < 4000) return {};
    std::vector<float> m ((size_t) n, 0.0f);
    for (auto& c : audio) for (size_t i = 0; i < m.size() && i < c.size(); ++i) m[i] += c[i] / (float) audio.size();
    const double r = sr / 16000.0, w = 12.0 * juce::jmax (1.0, r), fc = 0.92 / juce::jmax (1.0, r);
    constexpr int res = 256;
    std::vector<float> k ((size_t) (w * res) + 2);
    for (size_t i = 0; i < k.size(); ++i)
    {
        const double x = (double) i / res, z = juce::MathConstants<double>::pi * x * fc;
        k[i] = (float) (x >= w ? 0.0 : fc * (x < 1e-9 ? 1.0 : std::sin (z) / z) * (0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / w)));
    }
    std::vector<float> o ((size_t) ((double) n / r));
    for (size_t i = 0; i < o.size(); ++i)
    {
        const double p = (double) i * r;
        const long long lo = juce::jmax (0LL, (long long) std::ceil (p - w)), hi = juce::jmin (n - 1, (long long) std::floor (p + w));
        float v = 0;
        for (long long q = lo; q <= hi; ++q) v += m[(size_t) q] * k[(size_t) (std::abs ((double) q - p) * res)];
        o[i] = v;
    }
    return o;
}

std::vector<uint8_t> singCurve (const std::vector<std::vector<float>>& audio, long long n, double sr)
{
    if (audio.empty() || n < 2 || sr < 4000) return {};
    const int hop = juce::jmax (1, (int) std::lround (sr * 0.05)); const float pi2 = 2.0f * juce::MathConstants<float>::pi;
    const float ah = std::exp (-pi2 * 250.0f / (float) sr), al = 1.0f - std::exp (-pi2 * 3400.0f / (float) sr);
    struct Band { float h1 = 0, h2 = 0, x1 = 0, y1 = 0, l1 = 0, l2 = 0; float operator() (float x, float a, float b) { h1 = a * (h1 + x - x1); x1 = x; h2 = a * (h2 + h1 - y1); y1 = h1; l1 += b * (h2 - l1); l2 += b * (l1 - l2); return l2; } } mid, side;
    std::vector<float> lv; lv.reserve ((size_t) (n / hop) + 1); double em = 0, es = 0; int k = 0; const auto& L = audio[0]; const auto& R = audio[audio.size() > 1 ? 1 : 0];
    for (long long i = 0; i < n && i < (long long) L.size() && i < (long long) R.size(); ++i)
    {
        const float m = mid (0.5f * (L[(size_t) i] + R[(size_t) i]), ah, al), s = side (0.5f * (L[(size_t) i] - R[(size_t) i]), ah, al); em += (double) m * m; es += (double) s * s;
        if (++k == hop) { lv.push_back ((float) std::sqrt (juce::jmax (0.0, em - es) / hop)); em = es = 0; k = 0; }
    }
    if (lv.empty()) return {};
    auto srt = lv; std::sort (srt.begin(), srt.end()); const float top = juce::jmax (1.0e-5f, srt[(size_t) ((srt.size() - 1) * 0.97)]);
    std::vector<uint8_t> o; o.reserve (lv.size()); for (float v : lv) o.push_back ((uint8_t) juce::jlimit (0, 255, juce::roundToInt (255.0f * v / top)));
    return o;
}

// Pegel im Bereich der Stimme, ein Wert je 50 ms
static std::vector<float> voiceLevel (const std::vector<float>& x)
{
    constexpr int hop = 800;
    std::vector<float> o; o.reserve (x.size() / hop + 1);
    const float ah = std::exp (-2.0f * juce::MathConstants<float>::pi * 250.0f / 16000.0f), al = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 3400.0f / 16000.0f);
    float h1 = 0, h2 = 0, x1 = 0, l1 = 0, l2 = 0; double e = 0; int n = 0;
    for (float v : x)
    {
        h1 = ah * (h1 + v - x1); x1 = v; const float hp = h1; h2 = h2 + (1 - ah) * (hp - h2);
        l1 += al * (hp - h2 - l1); l2 += al * (l1 - l2); e += (double) l2 * l2;
        if (++n == hop) { o.push_back ((float) (10.0 * std::log10 (e / hop + 1e-12))); e = 0; n = 0; }
    }
    return o;
}
std::vector<Span> windows (const std::vector<float>& x)
{
    constexpr int hop = 800, per = 20;                                  // 20 Werte je Sekunde
    auto lv = voiceLevel (x);
    std::vector<Span> out;
    if (lv.empty()) return out;
    std::vector<float> sm (lv.size());                                  // geglättet über 0,35 s
    for (int i = 0; i < (int) lv.size(); ++i) { float s = 0; int c = 0; for (int k = juce::jmax (0, i - 3); k <= juce::jmin ((int) lv.size() - 1, i + 3); ++k) { s += lv[(size_t) k]; ++c; } sm[(size_t) i] = s / (float) c; }
    const float pk = *std::max_element (sm.begin(), sm.end());
    if (pk < -65.0f) return out;                                        // nur Stille
    const float still = juce::jmax (-62.0f, pk - 45.0f);
    const int N = (int) sm.size();
    for (int a = 0; a < N;)
    {
        while (a < N && sm[(size_t) a] < still) ++a;                    // Pausen überspringen
        if (a >= N) break;
        a = juce::jmax (out.empty() ? 0 : out.back().b / hop, a - 6);
        int b = juce::jmin (N, a + 28 * per);
        if (b < N) { int m = b - 1; for (int i = a + 20 * per; i < b; ++i) if (sm[(size_t) i] <= sm[(size_t) m]) m = i; b = m; }
        for (int i = a, run = 0; i < b; ++i)                            // eine lange Pause beendet das Stück
        {
            run = sm[(size_t) i] < still ? run + 1 : 0;
            if (run >= 3 * per && i - a > 4 * per) { b = i - run + 7; break; }
        }
        if (b - a >= per / 2)
        {
            Span s; s.a = a * hop; s.b = juce::jmin ((int) x.size(), b * hop);
            float t = 0; for (int i = a; i < b; ++i) t += sm[(size_t) i]; s.level = t / (float) (b - a);
            out.push_back (s);
        }
        a = juce::jmax (a + 1, b);
    }
    return out;
}

juce::uint64 fingerprint (const std::vector<std::vector<float>>& audio, long long n, double sr)
{
    juce::uint64 h = 1469598103934665603ull;
    auto mix = [&h] (juce::uint64 v) { h = (h ^ v) * 1099511628211ull; h ^= h >> 29; };
    mix ((juce::uint64) n); mix ((juce::uint64) juce::roundToInt (sr)); mix (audio.size());
    for (auto& c : audio) for (size_t i = 0; i < c.size(); i += 61) mix ((juce::uint64) (juce::int64) std::lround (c[i] * 8388607.0f));
    return h;
}
File cacheFile (juce::uint64 fp, const String& lang, int m)
{
    return base().getChildFile ("ChordDetector").getChildFile ("Songtexte").getChildFile (String::toHexString ((juce::int64) fp) + "_" + lang + "_" + String (m) + ".txt");
}
// eine Zeile je Wort: Anfang, Ende (Millisekunden), Text. Erste Zeile: Kennung und Sprache
bool loadCache (const File& f, std::vector<LyricWord>& w, String& lang)
{
    if (! f.existsAsFile()) return false;
    juce::StringArray l; l.addLines (f.loadFileAsString());
    if (l.isEmpty() || ! l[0].startsWith ("KMTXT1 ")) return false;
    lang = l[0].fromFirstOccurrenceOf (" ", false, false).trim(); w.clear();
    for (int i = 1; i < l.size(); ++i)
    {
        const auto t = l[i].fromFirstOccurrenceOf (" ", false, false).fromFirstOccurrenceOf (" ", false, false);
        const double a = l[i].getDoubleValue() / 1000.0, b = l[i].fromFirstOccurrenceOf (" ", false, false).getDoubleValue() / 1000.0;
        if (t.isNotEmpty() && b >= a) w.push_back ({ a, b, t.toStdString() });
    }
    return true;
}
void saveCache (const File& f, const std::vector<LyricWord>& w, const String& lang)
{
    f.getParentDirectory().createDirectory();
    juce::MemoryOutputStream o; o << "KMTXT1 " << lang << "\n";
    for (auto& x : w) o << juce::roundToInt (x.a * 1000) << " " << juce::roundToInt (x.b * 1000) << " " << String::fromUTF8 (x.text.c_str()) << "\n";
    f.replaceWithData (o.getData(), o.getDataSize());
}

static bool isLetter (const std::string& s) { for (unsigned char c : s) if (std::isalnum (c) || (c >= 0xC3 && c != 0xE2)) return true; return false; }
std::vector<LyricWord> makeWords (const std::vector<Piece>& ps, double from, double to)
{
    std::vector<LyricWord> w; int skip = 0;
    for (auto& p : ps)
    {
        std::string s = p.text;
        for (const char* n : { "\xe2\x99\xaa", "\xe2\x99\xab", "\xe2\x99\xa9" }) for (size_t k; (k = s.find (n)) != std::string::npos;) s.erase (k, 3);
        // [Musik], (Applaus), *singt*: weglassen. Fehlt das Ende der Klammer, geht es nach wenigen Stücken trotzdem weiter
        const auto star = s.find ('*');
        if (skip > 0) { --skip; if (s.find_first_of ("])*") != std::string::npos) skip = 0; continue; }
        if (s.find_first_of ("[(") != std::string::npos || star != std::string::npos)
        {
            if (s.find_first_of ("])") == std::string::npos && (star == std::string::npos || s.find ('*', star + 1) == std::string::npos)) skip = 8;
            continue;
        }
        const bool fresh = ! s.empty() && s[0] == ' ';
        while (! s.empty() && s[0] == ' ') s.erase (0, 1);
        if (s.empty()) continue;
        if (w.empty() || (fresh && isLetter (s))) { if (! isLetter (s) && w.empty()) continue; w.push_back ({ p.t, p.t, s }); }
        else w.back().text += s;
    }
    double last = from;
    for (auto& x : w) { x.a = juce::jlimit (from, juce::jmax (from, to - 0.05), juce::jmax (x.a, last)); last = x.a + 0.04; }
    for (size_t i = 0; i < w.size(); ++i) { const double next = i + 1 < w.size() ? w[i + 1].a : to; w[i].b = juce::jmax (w[i].a + 0.04, juce::jmin (next, w[i].a + 1.2)); }
    return w;
}
bool invented (const std::string& seg, float meanP, float noSpeech)
{
    const auto s = String::fromUTF8 (seg.c_str()).toLowerCase().trim();
    static const char* bad[] = { "untertitel", "amara.org", "copyright", "subtitles by", "subtitle by", "thanks for watching", "thank you for watching", "zuschauen", "zuschauer", "www.", "next video", "n\xc3\xa4" "chsten video", ".com", "please subscribe", "subscribe to", "like and subscribe", "im auftrag des", "im auftrag von", "swr 20", "zdf", "transcription by", "transcribed by", "captioned by" };
    for (auto* b : bad) if (s.contains (b)) return true;
    // Steht so etwas ganz allein in einem Abschnitt, stammt es fast immer aus einer Stelle ohne Gesang
    static const char* alone[] = { "vielen dank.", "vielen dank", "thank you.", "thank you", "you", "bye.", "bye", "danke.", "tsch\xc3\xbcss.", "." , "..." };
    for (auto* b : alone) if (s == String::fromUTF8 (b)) return true;
    if (meanP < 0.32f) return true;
    return noSpeech > 0.7f && meanP < 0.55f;
}
} // namespace lyrics

//==============================================================================
// Der Abbruch von whisper.cpp hängt an einer globalen Stelle: es hört immer nur einer gleichzeitig zu
static juce::CriticalSection& oneAtATime() { static juce::CriticalSection c; return c; }
// Die Abbruch-Frage kommt während des Rechnens sehr oft: dort läuft auch die Zeit-Anzeige weiter (nur einfache Werte setzen)
namespace { struct Abort
{
    std::function<bool()> quit; std::function<void()> tick; double last = 0;
    static bool ask (void* p)
    {
        auto& a = *static_cast<Abort*> (p);
        if (a.tick) { const double now = juce::Time::getMillisecondCounterHiRes(); if (now - a.last > 200.0) { a.last = now; a.tick(); } }
        return a.quit();
    }
}; }

void LyricEar::close() { if (ctx != nullptr) whisper_free (ctx); ctx = nullptr; ctxModel = -1; }

bool LyricEar::fetch (int m, std::function<bool()> quit, std::function<void (float)> progress, String& err)
{
    using namespace lyrics;
    const auto f = modelFile (m), part = f.getSiblingFile (f.getFileName() + ".part");
    const String net = kmlang::tr ("Download failed. Please check the internet connection and try again.", "Download fehlgeschlagen. Bitte Internetverbindung prüfen und noch einmal versuchen.");
    const String disk = kmlang::tr ("The language model cannot be saved. Is there enough disk space?", "Das Sprachmodell lässt sich nicht speichern. Ist genug Speicherplatz frei?");
    if (! f.getParentDirectory().createDirectory() || f.getParentDirectory().getBytesFreeOnVolume() < (juce::int64) model (m).mb * 1100000) { err = disk; return false; }
    part.deleteFile(); bool ok = true;
    {
        int status = 0;
        auto in = juce::URL (String ("https://huggingface.co/ggerganov/whisper.cpp/resolve/main/") + model (m).file).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs (20000).withNumRedirectsToFollow (8).withStatusCode (&status));
        if (quit()) return false;
        if (in == nullptr || status != 200) { err = net; return false; }
        juce::FileOutputStream out (part);
        if (! out.openedOk()) { err = disk; return false; }
        const juce::int64 total = in->getTotalLength() > 0 ? in->getTotalLength() : (juce::int64) model (m).mb * 1000000;
        juce::HeapBlock<char> b (1 << 17); juce::int64 n = 0;
        while (! quit()) { const int k = in->read (b, 1 << 17); if (k <= 0) break; if (! out.write (b, (size_t) k)) { err = disk; ok = false; break; } n += k; progress ((float) juce::jmin (0.99, (double) n / (double) total)); }
        out.flush();
    }
    if (quit() || ! ok) { part.deleteFile(); return false; }
    String sha; { juce::FileInputStream in (part); if (in.openedOk()) sha = juce::SHA256 (in).toHexString(); }       // nur die geprüfte Originaldatei wird benutzt
    if (sha != model (m).sha) { part.deleteFile(); err = net; return false; }
    if (! part.moveFileTo (f)) { err = disk; return false; }
    progress (1.0f); return true;
}

bool LyricEar::open (int m, String& err)
{
    if (ctx != nullptr && ctxModel == m) return true;
    if (ctx != nullptr) { whisper_free (ctx); ctx = nullptr; }
    whisper_log_set ([] (ggml_log_level, const char*, void*) {}, nullptr);
    auto cp = whisper_context_default_params(); cp.use_gpu = false; cp.flash_attn = false; cp.dtw_token_timestamps = true; cp.dtw_aheads_preset = (whisper_alignment_heads_preset) lyrics::model (m).heads;
    // Datei selbst öffnen: funktioniert auch mit Umlauten im Windows-Benutzernamen
    juce::FileInputStream in (lyrics::modelFile (m));
    if (in.openedOk())
    {
        whisper_model_loader ld { &in, [] (void* x, void* o, size_t n) -> size_t { size_t d = 0; while (d < n) { const int k = static_cast<juce::FileInputStream*> (x)->read (static_cast<char*> (o) + d, (int) juce::jmin<size_t> (n - d, 1 << 24)); if (k <= 0) break; d += (size_t) k; } return d; },
                                  [] (void* x) { return static_cast<juce::FileInputStream*> (x)->isExhausted(); }, [] (void*) {} };
        ctx = whisper_init_with_params (&ld, cp);
    }
    if (ctx == nullptr) { err = kmlang::tr ("The language model could not be loaded. Is there enough memory?", "Das Sprachmodell konnte nicht geladen werden. Ist genug Arbeitsspeicher frei?"); return false; }
    ctxModel = m; return true;
}

static std::vector<float> cut (const std::vector<float>& x, int a, int b)
{
    a = juce::jlimit (0, (int) x.size(), a); b = juce::jlimit (a, (int) x.size(), b);
    std::vector<float> y (x.begin() + a, x.begin() + b);
    float pk = 0; for (float v : y) pk = juce::jmax (pk, std::abs (v));
    if (pk > 1e-5f) for (auto& v : y) v *= 0.7f / pk;
    y.resize (juce::jmax<size_t> (y.size() + 8000, 24000), 0.0f);
    return y;
}

// Die Sprache entscheiden drei kräftige Stellen gemeinsam: ein Intro ohne Gesang würde sonst eine falsche raten
String LyricEar::vote (const std::vector<float>& x, const std::vector<lyrics::Span>& W, int threads)
{
    auto L = W; std::stable_sort (L.begin(), L.end(), [] (auto& p, auto& q) { return p.level > q.level; });
    const int n = whisper_lang_max_id() + 1; std::vector<double> sum ((size_t) n, 0.0); int got = 0;
    std::vector<lyrics::Span> take; for (auto& s : L) { if (s.b - s.a < 16000 * 8) continue; bool near = false; for (auto& t : take) near = near || std::abs (t.a - s.a) < 16000 * 35; if (! near) take.push_back (s); if (take.size() == 3) break; }
    if (take.empty()) for (auto& s : L) { take.push_back (s); break; }
    for (auto& s : take)
    {
        const auto y = cut (x, s.a, s.b); std::vector<float> p ((size_t) n, 0.0f);
        if (whisper_pcm_to_mel (ctx, y.data(), (int) y.size(), threads) != 0 || whisper_lang_auto_detect (ctx, 0, threads, p.data()) < 0) continue;
        for (int i = 0; i < n; ++i) sum[(size_t) i] += p[(size_t) i]; ++got;
    }
    if (got == 0) return "en";
    int best = 0; for (int i = 0; i < n; ++i) if (sum[(size_t) i] > sum[(size_t) best]) best = i;
    const int de = whisper_lang_id ("de"), en = whisper_lang_id ("en"), h = sum[(size_t) de] > sum[(size_t) en] ? de : en;
    if (best != h && sum[(size_t) best] < 0.6 * got && sum[(size_t) h] > 0.12 * got) best = h;      // unsicher: Deutsch und Englisch liegen am nächsten
    return whisper_lang_str (best);
}

bool LyricEar::hear (const std::vector<float>& x, int m, String& lang, std::function<bool()> quit, std::function<void (float)> progressOut, std::function<void (const std::vector<LyricWord>&)> words, String& err,
                     std::function<void (int, float)> stageOut)
{
    using namespace lyrics;
   #if JUCE_INTEL
    if (! juce::SystemStats::hasAVX2()) { err = kmlang::tr ("This processor is too old for lyrics detection (it does not support AVX2).", "Dieser Prozessor ist für die Texterkennung zu alt (AVX2 fehlt)."); return false; }
   #endif
    while (! oneAtATime().tryEnter()) { if (quit()) return false; juce::Thread::sleep (50); }
    struct Unlock { ~Unlock() { km_whisper_abort = nullptr; km_whisper_abort_data = nullptr; oneAtATime().exit(); } } unlock;
    Abort ab { quit, {} }; km_whisper_abort_data = &ab; km_whisper_abort = Abort::ask;
    if (! open (m, err)) return false;
    const int threads = juce::jlimit (1, 8, juce::SystemStats::getNumPhysicalCpus() / 2 + 1);       // Reaper soll nebenher spielen können
    const auto W = windows (x); std::vector<LyricWord> all;
    // Fortschritt: läuft nur vorwärts. Innerhalb eines Stücks meldet whisper selbst kaum etwas, also schätzt die Uhr weiter:
    // erwartete Rechenzeit = Länge des Stücks × gemessene Geschwindigkeit (vor dem ersten Stück ein vorsichtiger Startwert)
    float shown = 0.0f;
    std::function<void (float)> progress = [&] (float v) { if (v > shown) { shown = v; progressOut (v); } };
    auto stage = [&] (int st, float left) { if (stageOut) stageOut (st, left); };
    if (W.empty()) { words (all); progress (1.0f); return true; }
    stage (0, -1.0f);
    if (lang.isEmpty() || lang == "auto") { lang = vote (x, W, threads); if (quit()) return false; }
    double whole = 0, done = 0; for (auto& s : W) whole += s.b - s.a;
    double speed = m == 0 ? 2.5 : 0.8, spent = 0;                      // Rechensekunden je Sekunde Gesang
    bool measured = false;
    stage (1, -1.0f);
    struct Prog { std::function<void (float)>* f; double from, len; } pr { &progress, 0, 0 };
    double chunkStart = 0, chunkExpect = 1;
    ab.tick = [&]
    {
        const double el = (juce::Time::getMillisecondCounterHiRes() - chunkStart) * 0.001;
        const double frac = 1.0 - std::exp (-el / juce::jmax (0.5, chunkExpect));
        progress ((float) juce::jmin (0.999, pr.from + pr.len * 0.97 * frac));
        if (measured) stage (1, (float) juce::jmax (0.0, (whole - done) / 16000.0 * speed - el));
    };
    const std::string l = lang.toStdString();
    auto one = [&] (Span s, std::vector<LyricWord>& out) -> bool
    {
        const auto y = cut (x, s.a, s.b);
        auto p = whisper_full_default_params (WHISPER_SAMPLING_BEAM_SEARCH); p.beam_search.beam_size = 4; p.n_threads = threads;
        p.print_progress = p.print_realtime = p.print_timestamps = p.print_special = false; p.no_context = true; p.suppress_blank = true; p.language = l.c_str(); p.detect_language = false;
        p.abort_callback = Abort::ask; p.abort_callback_user_data = &ab;
        p.progress_callback = [] (whisper_context*, whisper_state*, int v, void* d) { auto& q = *static_cast<Prog*> (d); (*q.f) ((float) (q.from + q.len * juce::jlimit (0, 100, v) / 100.0)); }; p.progress_callback_user_data = &pr;
        if (whisper_full (ctx, p, y.data(), (int) y.size()) != 0 || quit()) return false;
        const double t0 = s.a / 16000.0, t1 = s.b / 16000.0; std::vector<Piece> ps; const auto eot = whisper_token_eot (ctx); std::string before; int same = 0;
        for (int q = 0; q < whisper_full_n_segments (ctx); ++q)
        {
            std::vector<Piece> sp; double sum = 0; std::string txt; const int nt = whisper_full_n_tokens (ctx, q);
            const double sa = whisper_full_get_segment_t0 (ctx, q) * 0.01, sb = whisper_full_get_segment_t1 (ctx, q) * 0.01;
            for (int t = 0; t < nt; ++t)
            {
                const auto d = whisper_full_get_token_data (ctx, q, t); if (d.id >= eot) continue;
                const char* s_ = whisper_full_get_token_text (ctx, q, t);
                sp.push_back ({ s_, t0 + (d.t_dtw >= 0 ? (double) d.t_dtw * 0.01 : sa + (sb - sa) * t / juce::jmax (1, nt)), d.p }); sum += d.p; txt += s_;
            }
            // Erfundenes hat keinen Halt im Ton: alle Wörter fallen auf denselben Augenblick. So schnell singt niemand
            if (! sp.empty())
            {
                int nw = 0; double lo = 1e9, hi = -1e9; for (auto& x : sp) { nw += ! x.text.empty() && x.text[0] == ' '; lo = juce::jmin (lo, x.t); hi = juce::jmax (hi, x.t); }
                if (nw >= 3 && hi - lo < 0.045 * nw) continue;
            }
            if (sp.empty() || invented (txt, (float) (sum / (double) sp.size()), whisper_full_get_segment_no_speech_prob (ctx, q))) continue;
            same = txt == before ? same + 1 : 0; before = txt;
            if (same >= 5) continue;                                    // hängt der Erkenner in einer Schleife, zählt sie nicht endlos
            ps.insert (ps.end(), sp.begin(), sp.end());
        }
        out = makeWords (ps, t0, t1); return true;
    };
    for (auto& s : W)
    {
        if (quit()) return false;
        pr.from = done / whole; pr.len = (s.b - s.a) / whole;
        chunkStart = juce::Time::getMillisecondCounterHiRes(); chunkExpect = (s.b - s.a) / 16000.0 * speed;
        std::vector<LyricWord> w; if (! one (s, w)) return false;
        if (! w.empty() && s.b / 16000.0 - w.back().b > 10.0)           // früh aufgehört: den Rest noch einmal für sich anhören
        {
            Span r = s; r.a = (int) (w.back().b * 16000.0); std::vector<LyricWord> z; pr.from += pr.len; pr.len = 0;
            if (! one (r, z)) return false; w.insert (w.end(), z.begin(), z.end());
        }
        spent += (juce::Time::getMillisecondCounterHiRes() - chunkStart) * 0.001;
        all.insert (all.end(), w.begin(), w.end()); done += s.b - s.a; words (all); progress ((float) (done / whole));
        speed = juce::jmax (0.05, spent / (done / 16000.0)); measured = true;
        stage (1, (float) ((whole - done) / 16000.0 * speed));
    }
    return true;
}
} // namespace kmcd
