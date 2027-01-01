// Mini-Host für den Chord Detector: lädt das gebaute VST3 über ARA, wartet auf Akkorde und Songtext und liest die Datei,
// die Session Director und Vocal Mix Designer lesen. Aufruf: detector_ara_test <vst3> [song.wav] [bild.png] [wörter,die,vorkommen,müssen]
#include <JuceHeader.h>
#include <ARAPlugin.h>
#include "../Source/KMChordLink.h"
using namespace juce;
static int bad = 0;
static void ok (bool c, const std::string& n_) { std::printf ("[%s] %s\n", c ? " OK " : "FAIL", n_.c_str()); std::fflush (stdout); if (! c) ++bad; }
static void pump (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); }

struct Session
{
    std::unique_ptr<AudioPluginInstance> plug; std::unique_ptr<ARAHostDocumentController> dc; std::unique_ptr<MusicalContext> ctx; std::unique_ptr<RegionSequence> seq;
    std::unique_ptr<FileAudioSource> src; std::unique_ptr<AudioModification> mod; std::unique_ptr<PlaybackRegion> reg; ARAHostModel::PlugInExtensionInstance ext;
    std::unique_ptr<ARAHostModel::PlaybackRendererInterface> rr;
    Session (AudioPluginFormatManager& fm, const PluginDescription& d, const File& wav, double at, const MemoryBlock* state = nullptr)
    {
        String err; ARAFactoryWrapper fac; bool got = false; auto p = fm.createPluginInstance (d, 48000, 512, err);
        if (! p) { std::printf ("%s\n", err.toRawUTF8()); return; }
        createARAFactoryAsync (*p, [&] (ARAFactoryWrapper f) { fac = std::move (f); got = true; });
        for (int i = 0; i < 100 && ! got; ++i) pump (10);
        if (fac.get() == nullptr) { std::printf ("keine ARA-Factory\n"); return; }
        dc = ARAHostDocumentController::create (std::move (fac), "Test", std::make_unique<AudioAccessController>(), std::make_unique<ArchivingController>(), std::make_unique<ContentAccessController>(), std::make_unique<ModelUpdateController>(), std::make_unique<PlaybackController>());
        if (! dc) return;
        const auto roles = ARA::kARAPlaybackRendererRole | ARA::kARAEditorRendererRole | ARA::kARAEditorViewRole;
        ext = dc->bindDocumentToPluginInstance (*p, roles, roles); auto& c = dc->getDocumentController();
        if (state != nullptr) p->setStateInformation (state->getData(), (int) state->getSize());
        {
            ARAEditGuard g (c); ctx = std::make_unique<MusicalContext> (c); seq = std::make_unique<RegionSequence> (c, *ctx, "Akkordspur"); src = std::make_unique<FileAudioSource> (c, wav); mod = std::make_unique<AudioModification> (c, *src); reg = std::make_unique<PlaybackRegion> (c, *seq, *mod, *src);
            auto q = ARAHostModel::PlaybackRegion::getEmptyProperties(); q.transformationFlags = ARA::kARAPlaybackTransformationNoChanges; const auto& f = src->getFormatReader();
            q.durationInModificationTime = q.durationInPlaybackTime = (double) f.lengthInSamples / f.sampleRate; q.startInModificationTime = 0; q.startInPlaybackTime = at; q.musicalContextRef = ctx->getPluginRef(); q.regionSequenceRef = seq->getPluginRef(); q.name = nullptr; q.color = nullptr; reg->getPlaybackRegion().update (q);
        }
        rr = std::make_unique<ARAHostModel::PlaybackRendererInterface> (ext.getPlaybackRendererInterface()); rr->add (reg->getPlaybackRegion());
        p->setNonRealtime (true); p->prepareToPlay (48000, 512); plug = std::move (p);
    }
    ~Session() { if (plug) { plug->releaseResources(); rr->remove (reg->getPlaybackRegion()); rr.reset(); } reg.reset(); mod.reset(); src.reset(); seq.reset(); ctx.reset(); plug.reset(); dc.reset(); }
};
static void picture (AudioPluginInstance& p, const File& f)
{
    std::unique_ptr<AudioProcessorEditor> ed (p.createEditorIfNeeded()); ok (ed != nullptr, "Fenster öffnet"); if (! ed) return;
    ed->setVisible (true);
   #if JUCE_WINDOWS
    ed->addToDesktop (0);
   #endif
    pump (900); auto im = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f); f.deleteFile(); FileOutputStream o (f); PNGImageFormat().writeImageToStream (im, o);
}
static File chordsWav()
{   // einfache Akkordfolge, 48 s
    const double sr = 44100; const int n = (int) (48 * sr); AudioBuffer<float> b (2, n); b.clear(); const int ch[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
    for (int i = 0; i < n; ++i) { const double t = i / sr; const int k = (int) (t / 2) % 4; const double u = std::fmod (t, 2.0); double v = 0; for (int m : ch[k]) for (int h = 1; h < 5; ++h) v += std::sin (MathConstants<double>::twoPi * 440 * std::pow (2, (m - 69) / 12.0) * h * t) / h; v *= .06 * std::exp (-u * .8) * jmin (1.0, u * 100); b.setSample (0, i, (float) v); b.setSample (1, i, (float) v); }
    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("km_akkorde.wav"); f.deleteFile(); WavAudioFormat w; std::unique_ptr<AudioFormatWriter> o (w.createWriterFor (new FileOutputStream (f), sr, 2, 16, {}, 0)); o->writeFromAudioSampleBuffer (b, 0, n); return f;
}
#if JUCE_WINDOWS
 #include <windows.h>
 #include <dbghelp.h>
 #pragma comment (lib, "dbghelp.lib")
// Absturzstelle mit Namen ausgeben
static DWORD mainThread = 0;
static LONG WINAPI crashed (EXCEPTION_POINTERS* e)
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->ExceptionCode != 0xE0001234 && e->ExceptionRecord->ExceptionCode != 0xC0000409) return EXCEPTION_CONTINUE_SEARCH;
    auto pr = GetCurrentProcess(); SymSetOptions (SYMOPT_LOAD_LINES | SYMOPT_UNDNAME); SymInitialize (pr, nullptr, TRUE);
    std::printf ("ABSTURZ %08lx, Thread %lu, Hauptthread %lu, Adresse %p, Ziel %llx\n", e->ExceptionRecord->ExceptionCode, GetCurrentThreadId(), mainThread, e->ExceptionRecord->ExceptionAddress, (unsigned long long) e->ExceptionRecord->ExceptionInformation[1]);
    CONTEXT c = *e->ContextRecord; STACKFRAME64 f {}; f.AddrPC.Offset = c.Rip; f.AddrStack.Offset = c.Rsp; f.AddrFrame.Offset = c.Rbp; f.AddrPC.Mode = f.AddrStack.Mode = f.AddrFrame.Mode = AddrModeFlat;
    for (int i = 0; i < 40 && StackWalk64 (IMAGE_FILE_MACHINE_AMD64, pr, GetCurrentThread(), &f, &c, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) && f.AddrPC.Offset; ++i)
    {
        alignas (SYMBOL_INFO) char buf[sizeof (SYMBOL_INFO) + 512] {}; auto* y = (SYMBOL_INFO*) buf; y->SizeOfStruct = sizeof (SYMBOL_INFO); y->MaxNameLen = 500; DWORD64 d = 0; DWORD ld = 0; IMAGEHLP_LINE64 l {}; l.SizeOfStruct = sizeof (l); IMAGEHLP_MODULE64 m {}; m.SizeOfStruct = sizeof (m);
        const bool n = SymFromAddr (pr, f.AddrPC.Offset, &d, y), z = SymGetLineFromAddr64 (pr, f.AddrPC.Offset, &ld, &l); SymGetModuleInfo64 (pr, f.AddrPC.Offset, &m);
        std::printf ("   #%d %s!%s %s:%lu\n", i, m.ModuleName, n ? y->Name : "?", z ? l.FileName : "", z ? l.LineNumber : 0ul);
    }
    std::fflush (stdout); TerminateProcess (pr, 99); return 0;
}
#endif
int main (int argc, char** argv)
{
   #if JUCE_WINDOWS
    mainThread = GetCurrentThreadId(); AddVectoredExceptionHandler (1, crashed); std::set_terminate ([] { std::printf ("std::terminate\n"); std::fflush (stdout); RaiseException (0xE0001234, 0, 0, nullptr); });
   #endif
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    ScopedJuceInitialiser_GUI init; if (argc < 2) return 2;
    const File wav = argc > 2 && String (argv[2]) != "-" ? File::getCurrentWorkingDirectory().getChildFile (argv[2]) : chordsWav(), pic = argc > 3 ? File::getCurrentWorkingDirectory().getChildFile (argv[3]) : File();
    const auto need = StringArray::fromTokens (argc > 4 ? String::fromUTF8 (argv[4]) : String(), ",", ""); const double at = 10.0;
    AudioPluginFormatManager fm; fm.addFormat (new VST3PluginFormat()); OwnedArray<PluginDescription> ds; for (auto* f : fm.getFormats()) f->findAllTypesForFile (ds, argv[1]);
    ok (ds.size() > 0 && ds[0]->hasARAExtension, "VST3 mit ARA gefunden"); if (ds.isEmpty()) return 1;
    // Ein ARA-Host muss die Plugin-Datei geladen lassen, bis auch das Dokument zu ist (Reaper entlädt sie ohnehin nicht)
   #if JUCE_WINDOWS
    DynamicLibrary keep; ok (keep.open (File (argv[1]).getChildFile ("Contents/x86_64-win/Chord Detector.vst3").getFullPathName()), "Plugin-Datei bleibt geladen");
   #endif
    kmchord::linkFile().deleteFile(); MemoryBlock state; const bool onlyClose = SystemStats::getEnvironmentVariable ("KM_CLOSE", {}).isNotEmpty();
    if (! onlyClose)
    {
        Session s (fm, *ds[0], wav, at); ok (s.plug != nullptr, "ARA-Dokument und Clip angelegt"); if (! s.plug) return 1;
        kmchord::Timeline t; int run_ = 0, row = 0, miss = 0, reads = 0, bothSeen = 0; float lastP = -1, back = 0; const auto t0 = Time::getMillisecondCounterHiRes(); double chordsAt = 0;
        const double limit = SystemStats::getEnvironmentVariable ("KM_WAIT", "240").getDoubleValue() * 1000;
        while (Time::getMillisecondCounterHiRes() - t0 < limit)
        {   // so liest auch der Session Director: die Datei muss jederzeit da und vollständig sein
            pump (25); if (reads == 0 && ! kmchord::linkFile().existsAsFile()) continue; ++reads; kmchord::Timeline n; if (! kmchord::read (n)) { ++miss; row = jmax (row, ++run_); continue; } run_ = 0;
            if (n.textState == 1) { if (n.textProgress < lastP) back = jmax (back, lastP - n.textProgress); lastP = n.textProgress; if (n.state == 1) ++bothSeen; }
            t = n; if (t.state == 2 && chordsAt == 0) chordsAt = Time::getMillisecondCounterHiRes() - t0; if (t.state == 2 && t.textState >= 2) break;
        }
        std::printf ("  Akkorde nach %.1f s, Text nach %.1f s, %d Lesungen, davon unlesbar %d, gleichzeitig gesehen %d\n", chordsAt / 1000, (Time::getMillisecondCounterHiRes() - t0) / 1000, reads, miss, bothSeen);
        ok (t.state == 2 && t.segs.size() >= 4 && t.segs.front().start >= at - .01, "Akkorde da, in Projektzeit"); ok (row <= 1 && miss * 500 <= reads, "Datei vollständig lesbar (höchstens einmal im Moment des Tauschens nicht, nächste Lesung klappt)"); ok (back < .02f, "Text-Fortschritt läuft nur vorwärts");
        std::printf ("  Textstand %d, Sprache %s, %d Wörter\n", t.textState, t.language.toRawUTF8(), (int) t.words.size()); String all; double prev = 0; bool order = true; for (auto& w : t.words) { all << w.text << " "; order = order && w.start >= prev - 1e-6 && w.end >= w.start && w.start >= at - .01; prev = w.start; } std::printf ("  %s\n", all.toRawUTF8());
        for (size_t i = 0; i < t.words.size() && need.size(); ++i) std::printf ("%s%.2f %s", i % 10 ? " | " : "\n    ", t.words[i].start - at, t.words[i].text.toRawUTF8()); std::printf ("\n");
        if (need.size()) { ok (t.textState == 2, "Songtext fertig"); {   // Lautstärke der Stimme für die Figur im Session Director: während der Wörter deutlich lauter als in den Pausen
                double in_ = 0, out_ = 0; int ni = 0, no = 0; for (size_t i = 0; i < t.voice.size(); ++i) { const double z = t.voiceStart + ((double) i + .5) * t.voiceStep; bool w_ = false, nah = false; for (auto& w : t.words) { w_ = w_ || (z >= w.start && z <= w.end); nah = nah || (z > w.start - .6 && z < w.end + .6); } if (w_) { in_ += t.voice[i]; ++ni; } else if (! nah) { out_ += t.voice[i]; ++no; } }
                std::printf ("  Stimme: %d Werte ab %.2f s, in Wörtern %.0f, in Pausen %.0f\n", (int) t.voice.size(), t.voiceStart, in_ / jmax (1, ni), out_ / jmax (1, no)); ok (t.voice.size() > 100 && std::abs (t.voiceStart - at) < .2 && ni > 20 && in_ / ni > 1.15 * out_ / jmax (1, no), "Lautstärke der Stimme kommt mit"); } ok (order, "Wörter in Projektzeit und Reihenfolge");
            const auto rg = StringArray::fromTokens (SystemStats::getEnvironmentVariable ("KM_VOCALS", {}), ",", ""); int out = 0; for (auto& w : t.words) { bool in = rg.isEmpty(); for (auto& r : rg) in = in || (w.start - at > r.getDoubleValue() - 1.5 && w.start - at < r.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() + 1.5); if (! in) { ++out; std::printf ("  ohne Gesang: %.1f %s\n", w.start - at, w.text.toRawUTF8()); } } ok (out <= 1, "in den Stellen ohne Gesang wird nichts erfunden"); int hit = 0; const auto low = all.toLowerCase(); for (auto& w : need) { if (low.contains (w.toLowerCase())) ++hit; else std::printf ("  fehlt: %s\n", w.toRawUTF8()); } ok (hit >= need.size() * 7 / 10, "Text erkannt: " + std::to_string (hit) + " von " + std::to_string (need.size()) + " Prüfwörtern"); }
        else ok (t.textState == 3 || t.textState == 2, "Text: ohne Sprachmodell sauber gemeldet oder fertig");
        const auto stamp = t.stamp; pump (1200); kmchord::Timeline u; ok (kmchord::read (u) && u.stamp == stamp && u.contentHash() == t.contentHash(), "Stempel bleibt gleich, solange sich die Akkorde nicht ändern");
        if (pic != File()) picture (*s.plug, pic);
        s.plug->getStateInformation (state); ok (state.getSize() >= 20, "Einstellung wird gespeichert");
        {   // zweites Projekt offen und wieder zu: die Akkorde des ersten müssen zurückkommen
            { Session z (fm, *ds[0], chordsWav(), 0); for (int i = 0; i < 400; ++i) { pump (50); if (kmchord::read (u) && u.state == 2 && u.stamp != stamp) break; } }
            for (int i = 0; i < 100; ++i) { pump (50); if (kmchord::read (u) && u.state == 2 && u.segs.size() == t.segs.size() && std::abs (u.segs.front().start - t.segs.front().start) < .01) break; } ok (u.state == 2 && u.segs.size() == t.segs.size() && u.words.size() == t.words.size(), "nach dem Schließen eines zweiten Projekts ist das Ergebnis wieder da");
        }
    }
    if (! onlyClose) { kmchord::Timeline u; ok (kmchord::read (u) && u.state == 0 && u.segs.empty(), "Projekt zu: keine alten Akkorde"); }
    if (need.size() && ! onlyClose)
    {   // wieder geöffnet: Text sofort aus dem Speicher
        const auto t0 = Time::getMillisecondCounterHiRes(); Session s (fm, *ds[0], wav, at, &state); kmchord::Timeline t; double when = 0; for (int i = 0; i < 1200; ++i) { pump (25); if (kmchord::read (t) && t.textState == 2 && t.words.size()) { when = Time::getMillisecondCounterHiRes() - t0; break; } } std::printf ("  Text nach dem Öffnen nach %.1f s\n", when / 1000); ok (when > 0 && when < 12000, "beim nächsten Öffnen ist der Text sofort da");
    }
    // mitten im Zuhören schließen: zu jedem Zeitpunkt sauber
    for (int i = 0; i < 24; ++i) { std::printf ("  zu nach %d ms\n", i * 110); std::fflush (stdout); { Session s (fm, *ds[0], i % 2 ? wav : chordsWav(), at, i % 3 ? &state : nullptr); pump (i * 110); std::printf ("  schliesst\n"); } std::printf ("  ist zu\n"); }
    ok (true, "mitten im Zuhören geschlossen, 24 Mal");
    std::printf ("Fehler: %d\n", bad); return bad ? 1 : 0;
}
