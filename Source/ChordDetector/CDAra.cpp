#include "CDAra.h"
#include "../KMLang.h"

#if JucePlugin_Enable_ARA
namespace kmcd
{
//==============================================================================
// Wiedergabe: die Akkord-Spur unverändert durchreichen
bool Renderer::processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime,
                             const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept
{
    buffer.clear();
    if (! positionInfo.getIsPlaying()) return true;
    const juce::ScopedTryReadLock lk (doc.modelLock);
    if (! lk.isLocked()) return true;
    const double t0 = (double) positionInfo.getTimeInSamples().orFallback (0) / sr;
    const int n = buffer.getNumSamples(), numCh = buffer.getNumChannels();
    for (auto* region : getPlaybackRegions())
    {
        auto* src = region->getAudioModification()->getAudioSource<AudioSource>();
        if (src == nullptr) continue;
        auto& sd = *src->data;
        if (sd.state.load() < 2 || sd.n < 2 || sd.audio.empty()) continue;
        const double ps = region->getStartInPlaybackTime(), pe = ps + region->getDurationInPlaybackTime();
        const double ms = region->getStartInAudioModificationTime();
        // gestreckte/gestauchte Region (z. B. Tempoänderung): Quellzeit pro Projektsekunde
        const double rate = region->getDurationInPlaybackTime() > 1e-9 ? region->getDurationInAudioModificationTime() / region->getDurationInPlaybackTime() : 1.0;
        const int k0 = juce::jlimit (0, n, (int) std::ceil ((ps - t0) * sr));
        const int k1 = juce::jlimit (0, n, (int) std::ceil ((pe - t0) * sr));
        for (int k = k0; k < k1; ++k)
        {
            const double pos = (((t0 + k / sr) - ps) * rate + ms) * sd.sr;
            const long long i = (long long) std::floor (pos);
            if (i < 0 || i + 1 >= sd.n) continue;
            const float fr = (float) (pos - (double) i);
            for (int c = 0; c < numCh; ++c)
            {
                const auto& a = sd.audio[(size_t) juce::jmin (c, sd.numCh - 1)];
                buffer.getWritePointer (c)[k] += a[(size_t) i] + fr * (a[(size_t) i + 1] - a[(size_t) i]);
            }
        }
    }
    return true;
}

//==============================================================================
Document::Document (const ARA::PlugIn::PlugInEntry* entry, const ARA::ARADocumentControllerHostInstance* instance)
    : juce::ARADocumentControllerSpecialisation (entry, instance), juce::Thread ("KM Chord Detector")
{
    stampCounter = juce::Time::currentTimeMillis();
    startThread (juce::Thread::Priority::low);
    textThread.startThread (juce::Thread::Priority::normal);        // nicht niedriger: die Rechen-Threads warten aufeinander
}

Document::~Document()
{
    signalThreadShouldExit(); textThread.signalThreadShouldExit();
    notify(); textThread.notify();
    textThread.stopThread (30000);
    stopThread (30000);
    const juce::ScopedLock sl (loadLock);
    for (auto& l : loads) delete l.reader;
    loads.clear();
    // Detector entfernt / Projekt zu: keine alten Akkorde stehen lassen. Hat inzwischen der Detector eines anderen offenen Projekts geschrieben, bleibt dessen Ergebnis stehen
    kmchord::Timeline there;
    if (kmchord::read (there) && there.stamp != current.stamp) return;
    kmchord::Timeline empty; empty.stamp = ++stampCounter;
    kmchord::write (empty);
}

void Document::startLoading (AudioSource* src)
{
    auto sd = src->data;
    if (sd->state.load() != 0) return;
    const char* nm = src->getName();
    sd->name = nm != nullptr ? juce::String::fromUTF8 (nm) : juce::String ("Akkorde");
    sd->sr = src->getSampleRate();
    sd->n = (long long) src->getSampleCount();
    sd->numCh = juce::jmax (1, (int) src->getChannelCount());
    sd->state = 1;
    const juce::ScopedLock sl (loadLock);
    loads.push_back ({ sd, new juce::ARAAudioSourceReader (src) });
    notify();
}

void Document::didEnableAudioSourceSamplesAccess (juce::ARAAudioSource* src, bool enable)
{
    if (enable) if (auto* s = dynamic_cast<AudioSource*> (src)) startLoading (s);
}

void Document::doUpdateAudioSourceContent (juce::ARAAudioSource* src, juce::ARAContentUpdateScopes scope)
{
    if (! scope.affectSamples()) return;
    auto* s = dynamic_cast<AudioSource*> (src);
    if (s == nullptr) return;
    {
        const juce::ScopedWriteLock wl (modelLock);
        s->data->dead = true;
        s->data = std::make_shared<SourceData>();
    }
    dirty = true;
    if (src->isSampleAccessEnabled()) startLoading (s);
}

bool Document::doOneLoad()
{
    Load ld;
    {
        const juce::ScopedLock sl (loadLock);
        if (loads.empty()) return false;
        ld = loads.front(); loads.erase (loads.begin());
    }
    auto& sd = *ld.sd;
    bool ok = sd.n > 0 && ! sd.dead;
    if (ok)
    {
        try { sd.audio.assign ((size_t) sd.numCh, std::vector<float> ((size_t) sd.n, 0.0f)); }
        catch (...) { ok = false; }
    }
    constexpr int chunk = 1 << 16;
    std::vector<float*> ptrs ((size_t) sd.numCh);
    for (long long pos = 0; ok && pos < sd.n; pos += chunk)
    {
        if (threadShouldExit() || sd.dead) { ok = false; break; }
        const int m = (int) std::min<long long> (chunk, sd.n - pos);
        for (int c = 0; c < sd.numCh; ++c) ptrs[(size_t) c] = sd.audio[(size_t) c].data() + pos;
        ok = ld.reader->read (ptrs.data(), sd.numCh, pos, m);
        sd.phase = 0;
        sd.progress = 0.25f * (float) ((double) (pos + m) / (double) sd.n);
        dirty = true;
        if (const double now = juce::Time::getMillisecondCounterHiRes(); now > nextShow) { nextShow = now + 300.0; rebuildTimeline(); }
    }
    juce::MessageManager::callAsync ([r = ld.reader] { delete r; });
    if (! ok) { sd.state = 4; sd.audio.clear(); dirty = true; return true; }

    // Akkorde erkennen
    sd.state = 2;
    const auto grid = gridFor (&sd);
    analyse (sd, grid.empty() ? nullptr : &grid);
    if (threadShouldExit() || sd.dead) return true;
    sd.progress = 1.0f;
    sd.state = 3;
    dirty = true;
    return true;
}

// beide Erkennungen: bisherige (Einzelspur, schnell) und die für komplette Songs (mit Drums/Gesang)
void Document::analyse (SourceData& sd, const std::vector<double>* grid)
{
    std::vector<float> mono ((size_t) sd.n, 0.0f);
    for (int c = 0; c < sd.numCh; ++c)
        for (long long i = 0; i < sd.n; ++i) mono[(size_t) i] += sd.audio[(size_t) c][(size_t) i] / (float) sd.numCh;
    const int hop = juce::jmax (1, juce::roundToInt (sd.sr / 100.0));
    sd.phase = 1; sd.progress = 0.25f;
    auto res = km::chords::detectOffline (mono.data(), sd.n, sd.sr, hop);
    sd.progress = 0.3f;
    if (threadShouldExit() || sd.dead) return;
    std::atomic<bool> cancel { false };
    float prog = 0;
    km::chords::full::Options opt;
    opt.gridBeats = grid; opt.progress = &prog;
    struct Watch : juce::Thread   // Fortschritt/Abbruch weiterreichen, während die große Analyse läuft
    {
        Watch (SourceData& s, std::atomic<bool>& c, float& p, Document& o) : juce::Thread ("KM CD watch"), sd (s), cancel (c), pr (p), owner (o) {}
        void run() override { while (! threadShouldExit()) { sd.progress = 0.3f + 0.65f * pr; if (owner.threadShouldExit() || sd.dead) cancel = true; if (++n % 3 == 0) { owner.dirty = true; owner.rebuildTimeline(); } wait (100); } }
        int n = 0;      // Zwischenstände (Fortschritt, schon erkannter Text) laufend weitergeben
        SourceData& sd; std::atomic<bool>& cancel; float& pr; Document& owner;
    } watch (sd, cancel, prog, *this);
    opt.cancel = &cancel;
    watch.startThread();
    auto full = km::chords::full::analyze (mono.data(), sd.n, sd.sr, opt);
    watch.stopThread (30000);      // nie hart beenden: er könnte gerade die Datei schreiben
    if (threadShouldExit() || sd.dead) return;
    sd.phase = 2; sd.progress = 0.96f;
    const bool fullMix = full.percussive > 0.28;
    auto parts = km::songparts::analyze (full, fullMix);     // nur aus der Musik, der Songtext redet nicht mit
    sd.progress = 1.0f;
        const juce::ScopedWriteLock wl (modelLock);   // Ergebnisse auf einmal tauschen (Zeitleiste liest unter Lese-Sperre)
    sd.chords = std::move (res);
    sd.chordsFull = std::move (full.chord);
    sd.qualFull = std::move (full.quality);
    sd.percussive = (float) full.percussive;
    sd.gridUsed = full.gridUsed;
    sd.gridUsedBeats = grid != nullptr ? *grid : std::vector<double>();
    sd.parts = std::move (parts);
}

// Tempo-Raster der DAW (ARA-Tempoliste) in Schläge der jeweiligen Aufnahme umrechnen – läuft auf dem Message-Thread
void Document::captureGrid()
{
    std::vector<std::pair<const SourceData*, std::vector<double>>> out;
    bool any = false;
    {
        const juce::ScopedReadLock lk (modelLock);
        if (auto* d = getDocument())
            for (auto* seq : d->getRegionSequences())
            {
                auto* mc = seq->getMusicalContext();
                if (mc == nullptr) continue;
                std::vector<std::pair<double, double>> tempo;   // (Sekunde, Viertel)
                {
                    const ARA::PlugIn::HostContentReader<ARA::kARAContentTypeTempoEntries> rd (mc);
                    if (rd)
                        for (ARA::ARAInt32 i = 0; i < rd.getEventCount(); ++i)
                        {
                            const auto e = rd.getDataForEvent (i);
                            tempo.push_back ({ e.timePosition, e.quarterPosition });
                        }
                }
                if (tempo.size() < 2) continue;
                std::sort (tempo.begin(), tempo.end());
                auto timeOfQ = [&] (double q)
                {
                    size_t k = 1; while (k + 1 < tempo.size() && tempo[k].second < q) ++k;
                    const auto& a = tempo[k - 1]; const auto& b = tempo[k];
                    const double dq = b.second - a.second;
                    return dq > 1e-9 ? a.first + (q - a.second) * (b.first - a.first) / dq : a.first;
                };
                auto qOfTime = [&] (double t)
                {
                    size_t k = 1; while (k + 1 < tempo.size() && tempo[k].first < t) ++k;
                    const auto& a = tempo[k - 1]; const auto& b = tempo[k];
                    const double dt = b.first - a.first;
                    return dt > 1e-9 ? a.second + (t - a.first) * (b.second - a.second) / dt : a.second;
                };
                for (auto* region : seq->getPlaybackRegions())
                {
                    auto* src = region->getAudioModification()->getAudioSource<AudioSource>();
                    if (src == nullptr) continue;
                    const SourceData* key = src->data.get();
                    bool have = false; for (auto& g : out) have = have || g.first == key;
                    if (have) continue;                          // pro Aufnahme die erste Platzierung
                    const double ps = region->getStartInPlaybackTime(), pd = region->getDurationInPlaybackTime();
                    const double ms = region->getStartInAudioModificationTime(), md = region->getDurationInAudioModificationTime();
                    const double rate = pd > 1e-9 && md > 1e-9 ? md / pd : 1.0;
                    const double srcLen = src->getSampleRate() > 0 ? (double) src->getSampleCount() / src->getSampleRate() : 0.0;
                    // Projektzeit, in der die Aufnahme (Sekunde 0 … Ende) liegen würde
                    const double tA = ps - ms / rate, tB = ps + (srcLen - ms) / rate;
                    std::vector<double> beats;
                    for (double q = std::ceil (qOfTime (tA)); ; q += 1.0)
                    {
                        const double t = timeOfQ (q);
                        if (t > tB || beats.size() > 200000) break;
                        const double sSec = ms + (t - ps) * rate;
                        if (sSec >= 0) beats.push_back (sSec * 100.0);
                    }
                    if (beats.size() >= 8) { out.push_back ({ key, std::move (beats) }); any = true; }
                }
            }
    }
    anyGrid = any;
    bool changed = false;
    {
        const juce::ScopedLock sl (gridLock);
        for (auto& g : out)
        {
            const std::vector<double>* old = nullptr;
            for (auto& o : grids) if (o.first == g.first) old = &o.second;
            auto differs = [] (const std::vector<double>& a, const std::vector<double>& b)
            {
                if (a.size() != b.size()) return true;
                for (size_t i = 0; i < a.size(); ++i) if (std::abs (a[i] - b[i]) > 1.0) return true;
                return false;
            };
            if (old == nullptr || differs (*old, g.second)) changed = true;
        }
        grids = std::move (out);
    }
    if (changed) { reanalyseAt = juce::Time::getMillisecondCounterHiRes() + 1500.0; notify(); }   // kurz warten, falls weiter geschoben wird
}

std::vector<double> Document::gridFor (const SourceData* sd)
{
    const juce::ScopedLock sl (gridLock);
    for (auto& g : grids) if (g.first == sd) return g.second;
    return {};
}

bool Document::liveProgress (float& p, int& phase, int& done, int& total)
{
    const juce::ScopedTryReadLock lk (modelLock);
    if (! lk.isLocked()) return false;
    auto* d = getDocument();
    if (d == nullptr) return false;
    float sum = 0; bool running = false; done = 0; total = 0; phase = 0;
    for (auto* src : d->getAudioSources<AudioSource>())
    {
        auto sd = src->data;
        if (sd == nullptr || sd->dead) continue;
        const int st = sd->state.load();
        if (st == 4) continue;                                  // nicht lesbar – zählt nicht mit
        ++total;
        if (st == 3) { ++done; sum += 1.0f; continue; }
        running = true;
        sum += juce::jlimit (0.0f, 1.0f, sd->progress.load());
        phase = juce::jmax (phase, sd->phase.load());
    }
    p = total > 0 ? sum / (float) total : 0.0f;
    return running;
}

// Akkord-Folge in Projektzeit aus allen Regionen dieses Dokuments
void Document::rebuildTimeline()
{
    const juce::ScopedLock once (rebuildLock);
    kmchord::Timeline tl;
    {
        const juce::ScopedTryReadLock lk (modelLock);
        if (! lk.isLocked()) return;
        dirty = false;
        int total = 0, finished = 0; float prog = 0; int nTot = 0, nFull = 0;
        if (auto* d = getDocument())
            for (auto* seq : d->getRegionSequences())
                for (auto* region : seq->getPlaybackRegions())
                {
                    auto* src = region->getAudioModification()->getAudioSource<AudioSource>();
                    if (src == nullptr) continue;
                    auto sd = src->data;
                    ++total;
                    const int st = sd->state.load();
                    if (st == 3) ++finished;
                    prog += st == 3 ? 1.0f : sd->progress.load();
                    if (tl.trackName.isEmpty())
                        if (const char* nm = seq->getName()) tl.trackName = juce::String::fromUTF8 (nm);
                    {   // Songtext dieser Region in Projektzeit (kommt auch schon, bevor die Akkorde fertig sind)
                        const double ps1 = region->getStartInPlaybackTime(), pe1 = ps1 + region->getDurationInPlaybackTime();
                        const double ms1 = region->getStartInAudioModificationTime(), md1 = region->getDurationInAudioModificationTime();
                        const double rate1 = (pe1 - ps1) > 1e-9 && md1 > 1e-9 ? md1 / (pe1 - ps1) : 1.0;
                        if (textMode.load() > 0)
                        {
                            const juce::ScopedLock sl (sd->textLock);
                            for (auto& w : sd->words)
                            {
                                if (w.a < ms1 - 0.05 || w.a >= ms1 + md1) continue;
                                kmchord::Word q; q.start = juce::jmax (ps1, ps1 + (w.a - ms1) / rate1); q.end = juce::jlimit (q.start, pe1, ps1 + (w.b - ms1) / rate1); q.text = juce::String::fromUTF8 (w.text.c_str());
                                tl.words.push_back (q);
                            }
                            if (tl.language.isEmpty()) tl.language = sd->language;
                            if (! sd->voice.empty() && ! sd->words.empty() && pe1 > ps1)
                            {   // Lautstärke der Stimme in Projektzeit
                                if (tl.voice.empty()) tl.voiceStart = ps1;
                                if (ps1 < tl.voiceStart) { const auto add = (size_t) std::ceil ((tl.voiceStart - ps1) / tl.voiceStep); tl.voice.insert (tl.voice.begin(), add, (uint8_t) 0); tl.voiceStart -= (double) add * tl.voiceStep; }
                                const auto i0 = (size_t) ((ps1 - tl.voiceStart) / tl.voiceStep), i1 = juce::jmin ((size_t) 1000000, (size_t) std::ceil ((pe1 - tl.voiceStart) / tl.voiceStep)); if (tl.voice.size() < i1) tl.voice.resize (i1, 0);
                                for (size_t i = i0; i < i1; ++i) { const double q = (ms1 + (tl.voiceStart + ((double) i + 0.5) * tl.voiceStep - ps1) * rate1) / 0.05; if (q >= 0 && q < (double) sd->voice.size()) tl.voice[i] = juce::jmax (tl.voice[i], sd->voice[(size_t) q]); }
                            }
                        }
                    }
                    if (st != 3) continue;
                    {   // Songteile dieser Region in Projektzeit
                        const double ps0 = region->getStartInPlaybackTime(), pe0 = ps0 + region->getDurationInPlaybackTime();
                        const double ms0 = region->getStartInAudioModificationTime(), md0 = region->getDurationInAudioModificationTime();
                        const double rate0 = (pe0 - ps0) > 1e-9 && md0 > 1e-9 ? md0 / (pe0 - ps0) : 1.0;
                        for (auto& p : sd->parts)
                        {
                            kmchord::PartSeg q;
                            q.start = juce::jlimit (ps0, pe0, ps0 + (p.start * 0.01 - ms0) / rate0);
                            q.end = juce::jlimit (ps0, pe0, ps0 + (p.end * 0.01 - ms0) / rate0);
                            if (q.end - q.start < 0.5) continue;
                            q.name = juce::String (p.name); q.kind = juce::String (p.kind); q.letter = juce::String (p.letter); q.conf = p.conf;
                            tl.parts.push_back (q);
                        }
                    }
                    const int modeNow = mode.load();
                    const bool useFull = ! sd->chordsFull.empty() && (modeNow == 2 || (modeNow == 0 && sd->percussive > 0.28f));
                    ++nTot; if (useFull) ++nFull;
                    const auto& chs = useFull ? sd->chordsFull : sd->chords;
                    const double ps = region->getStartInPlaybackTime(), pe = ps + region->getDurationInPlaybackTime();
                    const double ms = region->getStartInAudioModificationTime();
                    // Tempoänderung mit Strecken: Region spielt die Quelle schneller/langsamer ab -> Zeiten umrechnen
                    const double md = region->getDurationInAudioModificationTime();
                    const double rate = (pe - ps) > 1e-9 && md > 1e-9 ? md / (pe - ps) : 1.0;
                    int curC = -2; double segStart = 0;
                    const long long f0 = juce::jmax (0LL, (long long) std::floor (ms * 100.0));
                    const long long f1 = juce::jmin ((long long) chs.size(), (long long) std::ceil ((ms + md) * 100.0));
                    int curQ = 0;
                    for (long long f = f0; f <= f1; ++f)
                    {
                        const int c = f < f1 ? chs[(size_t) f] : -3;
                        const int q = useFull && f < f1 && (size_t) f < sd->qualFull.size() ? sd->qualFull[(size_t) f] : ((c & 1) ? 1 : 0);
                        const double t = juce::jlimit (ps, pe, ps + (f * 0.01 - ms) / rate);
                        if (c != curC || q != curQ)
                        {
                            if (curC >= 0 && t > segStart) { kmchord::Segment sg; sg.start = segStart; sg.end = t; sg.chord = curC; sg.quality = (uint8_t) curQ; tl.segs.push_back (sg); }
                            curC = c; curQ = q; segStart = t;
                        }
                    }
                }
        detectedFull = nFull; detectedTotal = nTot;
        tl.state = total == 0 ? 0 : (finished == total ? 2 : 1);
        tl.progress = total > 0 ? prog / (float) total : 0.0f;
    }
    std::stable_sort (tl.words.begin(), tl.words.end(), [] (const kmchord::Word& a, const kmchord::Word& b) { return a.start < b.start; });
    {
        const auto ti = textInfo();
        tl.textState = ti.phase == textReady ? 2 : ti.phase == textListening || ti.phase == textDownload ? 1 : ti.phase == textNoModel ? 3 : ti.phase == textError ? 4 : 0;
        tl.textProgress = ti.phase == textReady ? 1.0f : ti.phase == textListening ? ti.progress : 0.0f;
    }
    std::sort (tl.segs.begin(), tl.segs.end(), [] (const kmchord::Segment& a, const kmchord::Segment& b) { return a.start < b.start; });
    for (size_t i = 1; i < tl.segs.size(); ++i)                    // Überlappungen kappen
        if (tl.segs[i].start < tl.segs[i - 1].end) tl.segs[i - 1].end = tl.segs[i].start;
    tl.segs.erase (std::remove_if (tl.segs.begin(), tl.segs.end(), [] (const kmchord::Segment& s) { return s.end - s.start < 0.005; }), tl.segs.end());
    std::sort (tl.parts.begin(), tl.parts.end(), [] (const kmchord::PartSeg& a, const kmchord::PartSeg& b) { return a.start < b.start; });
    {   // manuelle Korrekturen auf dieselbe Stelle in den Wiederholungen übertragen (gleicher Songteil, z. B. alle Refrains)
        const juce::ScopedLock sl (ovLock);
        std::vector<Override> extra;
        for (auto& o : overrides)
        {
            const kmchord::PartSeg* src = nullptr;
            for (auto& p : tl.parts) if (o.t >= p.start && o.t < p.end && p.letter.isNotEmpty()) { src = &p; break; }
            if (src == nullptr) continue;
            for (auto& p : tl.parts)
            {
                if (&p == src || p.letter != src->letter) continue;
                const double t2 = p.start + (o.t - src->start);
                if (t2 >= p.end) continue;
                bool own = false;                                       // dort schon selbst korrigiert? Dann bleibt das
                for (auto& o2 : overrides) own = own || (o2.t >= p.start && o2.t < p.end && std::abs ((o2.t - p.start) - (o.t - src->start)) < 0.25);
                if (! own) extra.push_back ({ t2, o.chord });
            }
        }
        for (auto& o : extra)
            for (auto& sg : tl.segs)
                if (o.t >= sg.start && o.t < sg.end && ! sg.manual) { sg.chord = o.chord; sg.quality = (uint8_t) (o.chord >= 0 && (o.chord & 1) ? 1 : 0); sg.manual = true; break; }
    }
    {   // manuelle Korrekturen des Nutzers anwenden
        const juce::ScopedLock sl (ovLock);
        for (auto& o : overrides)
            for (auto& sg : tl.segs)
                if (o.t >= sg.start && o.t < sg.end) { sg.chord = o.chord; sg.quality = (uint8_t) (o.chord >= 0 && (o.chord & 1) ? 1 : 0); sg.manual = true; break; }
    }
    tl.segs.erase (std::remove_if (tl.segs.begin(), tl.segs.end(), [] (const kmchord::Segment& s) { return s.chord < 0 && ! s.manual; }), tl.segs.end());
    {   // gleiche Akkorde direkt hintereinander zusammenfassen
        std::vector<kmchord::Segment> merged;
        for (auto& sg : tl.segs)
        {
            if (! merged.empty() && merged.back().chord == sg.chord && merged.back().quality == sg.quality && sg.start - merged.back().end < 0.02)
                { merged.back().end = sg.end; merged.back().manual = merged.back().manual || sg.manual; }
            else merged.push_back (sg);
        }
        tl.segs = std::move (merged);
    }
    uint64_t h = tl.contentHash();
    {   // Songteile und Akkordarten gehören auch dazu (Datei neu schreiben, wenn sie sich ändern)
        juce::String k;
        for (auto& p : tl.parts) k << p.name << juce::roundToInt (p.start * 10.0) << p.letter;
        for (auto& sg : tl.segs) k << (int) sg.quality;
        h ^= (uint64_t) k.hashCode64() * 31u;
    }
    uint64_t th = 0;
    {   // Songtext: ändert den Stempel nicht, die Akkorde bleiben ja dieselben
        juce::String k; k << tl.textState << "|" << juce::roundToInt (tl.textProgress * 100.0f) << "|" << tl.language << "|" << (int) tl.words.size() << "|" << (int) tl.voice.size();
        for (auto& w : tl.words) k << w.text << juce::roundToInt (w.start * 100.0);
        th = (uint64_t) k.hashCode64();
    }
    if (h != lastWritten || tl.state != lastState || tl.state == 1 || th != lastText)
    {
        tl.stamp = ++stampCounter;
        if (h == lastWritten && tl.state == lastState) tl.stamp = current.stamp;   // nur Fortschritt
        if (kmchord::write (tl)) { lastWritten = h; lastState = tl.state; lastText = th; }
        else dirty = true;                                          // Datei war gesperrt: gleich noch einmal
    }
    else tl.stamp = current.stamp;
    const juce::ScopedLock sl (tlLock);
    current = tl;
}

void Document::setOverride (double t0, double t1, int chord)
{
    {
        const juce::ScopedLock sl (ovLock);
        overrides.erase (std::remove_if (overrides.begin(), overrides.end(), [&] (const Override& o) { return o.t >= t0 && o.t < t1; }), overrides.end());
        overrides.push_back ({ 0.5 * (t0 + t1), chord });
    }
    dirty = true; notify();
}

void Document::clearOverrides (double t0, double t1)
{
    {
        const juce::ScopedLock sl (ovLock);
        overrides.erase (std::remove_if (overrides.begin(), overrides.end(), [&] (const Override& o) { return o.t >= t0 && o.t < t1; }), overrides.end());
    }
    dirty = true; notify();
}

juce::MemoryBlock Document::saveOverrides()
{
    juce::MemoryOutputStream mo;
    const juce::ScopedLock sl (ovLock);
    mo.writeInt (0x4B4D4F32);   // "KMO2": Erkennungsart + Korrekturen
    mo.writeInt (mode.load());
    mo.writeInt ((int) overrides.size());
    for (auto& o : overrides) { mo.writeDouble (o.t); mo.writeInt (o.chord); }
    mo.writeInt (0x4B4D5458); mo.writeInt (textMode.load());        // "KMTX": Songtext aus/automatisch/Sprache (ältere Fassungen lesen hier nicht mehr)
    return mo.getMemoryBlock();
}

void Document::loadOverrides (const void* data, size_t size)
{
    juce::MemoryInputStream in (data, size, false);
    if (size < 8) return;
    const int magic = in.readInt();
    if (magic != 0x4B4D4F56 && magic != 0x4B4D4F32) return;
    if (magic == 0x4B4D4F32) mode = juce::jlimit (0, 2, in.readInt());
    const int n = in.readInt();
    if (n < 0 || n > 100000) return;
    std::vector<Override> v ((size_t) n);
    for (auto& o : v) { o.t = in.readDouble(); o.chord = in.readInt(); }
    if (in.getNumBytesRemaining() >= 8 && in.readInt() == 0x4B4D5458) { textMode = juce::jlimit (0, 3, in.readInt()); textThread.notify(); }
    { const juce::ScopedLock sl (ovLock); overrides = std::move (v); }
    dirty = true; notify();
}

bool Document::doStoreObjectsToStream (juce::ARAOutputStream& out, const juce::ARAStoreObjectsFilter*) noexcept
{
    const auto mb = saveOverrides();
    const juce::int64 n = (juce::int64) mb.getSize();
    return out.write (&n, sizeof (n)) && out.write (mb.getData(), mb.getSize());
}

bool Document::doRestoreObjectsFromStream (juce::ARAInputStream& in, const juce::ARARestoreObjectsFilter*) noexcept
{
    juce::int64 n = 0;
    if (in.read (&n, (int) sizeof (n)) != (int) sizeof (n) || n <= 0 || n > (1 << 22)) return true;
    juce::MemoryBlock mb ((size_t) n);
    if (in.read (mb.getData(), (int) n) == (int) n) loadOverrides (mb.getData(), mb.getSize());
    return true;
}

void Document::run()
{
    while (! threadShouldExit())
    {
        bool worked = doOneLoad();
        if (! worked && reanalyseAt > 0 && juce::Time::getMillisecondCounterHiRes() >= reanalyseAt)
        {   // Tempo-Raster hat sich geändert: betroffene Aufnahmen neu auswerten (Audio liegt schon im Speicher)
            reanalyseAt = 0;
            std::vector<std::shared_ptr<SourceData>> todo;
            {
                const juce::ScopedReadLock lk (modelLock);
                if (auto* d = getDocument())
                    for (auto* src : d->getAudioSources<AudioSource>())
                    {
                        auto sd = src->data;
                        if (sd->state.load() != 3 || sd->dead) continue;
                        const auto g = gridFor (sd.get());
                        bool same = g.size() == sd->gridUsedBeats.size();
                        for (size_t i = 0; same && i < g.size(); ++i) same = std::abs (g[i] - sd->gridUsedBeats[i]) <= 1.0;
                        if (! same) todo.push_back (sd);
                    }
            }
            for (auto& sd : todo)
            {
                if (threadShouldExit()) break;
                sd->state = 2; sd->progress = 0.25f; dirty = true; rebuildTimeline();
                const auto g = gridFor (sd.get());
                analyse (*sd, g.empty() ? nullptr : &g);
                if (! sd->dead) sd->state = 3;
                dirty = true; worked = true;
            }
        }
        if (dirty.load()) rebuildTimeline();
        if (const double now = juce::Time::getMillisecondCounterHiRes(); now > nextCheck)
        {   // Ein anderes Projekt mit Chord Detector wurde geschlossen und hat die gemeinsame Datei geleert: das eigene Ergebnis wieder hinlegen
            nextCheck = now + 2000.0; kmchord::Timeline there;
            if (lastState > 0 && (! kmchord::linkFile().existsAsFile() || (kmchord::read (there) && there.state == 0 && there.stamp != current.stamp))) { lastState = -1; dirty = true; }
        }
        if (! worked) wait (reanalyseAt > 0 ? 100 : 300);
    }
}

//==============================================================================
// Songtext: eigener Thread. Beginnt, sobald das Audio gelesen ist, also gleichzeitig mit der Akkord-Erkennung
Document::TextInfo Document::textInfo()
{
    TextInfo t; const int m = textMode.load();
    if (m == 0) return t;
    bool seen = false;
    int n = 0, done = 0; float sum = 0; bool any = false;
    {
        const juce::ScopedTryReadLock lk (modelLock);
        seen = lk.isLocked();
        if (seen)
            if (auto* d = getDocument())
                for (auto* src : d->getAudioSources<AudioSource>())
                {
                    auto sd = src->data;
                    if (sd == nullptr || sd->dead || sd->state.load() == 4) continue;
                    ++n; const int s = sd->textState.load();
                    if (s == SourceData::tDone) { ++done; sum += 1.0f; }
                    else if (s == SourceData::tListen) { sum += sd->textProgress.load(); t.stage = sd->textStage.load(); t.secondsLeft = juce::jmax (t.secondsLeft, sd->textLeft.load()); }
                    if (sd->state.load() >= 2) any = true;
                    const juce::ScopedLock sl (sd->textLock); t.words += (int) sd->words.size(); if (t.language.isEmpty()) t.language = sd->language;
                }
    }
    const juce::ScopedLock sl (textErrLock); t.error = textErr;
    if (! seen) return lastInfo;                                    // Projekt wird gerade bearbeitet: Anzeige bleibt stehen
    if (downloading.load()) { t.phase = textDownload; t.progress = downloadProgress.load(); }
    else if (t.error.isNotEmpty()) t.phase = textError;
    else if (n > 0 && done == n) { t.phase = textReady; t.progress = 1.0f; }
    else if (lyrics::bestModel() < 0) t.phase = textNoModel;
    else if (n > 0 && any) { t.phase = textListening; t.progress = juce::jlimit (0.0f, 1.0f, sum / (float) n); }
    else t.phase = textIdle;
    return lastInfo = t;
}

std::vector<std::shared_ptr<SourceData>> Document::textTodo (const juce::String& want)
{
    std::vector<std::shared_ptr<SourceData>> out;
    const juce::ScopedTryReadLock lk (modelLock);
    if (lk.isLocked())
        if (auto* d = getDocument())
            for (auto* src : d->getAudioSources<AudioSource>())
            {
                auto sd = src->data; const int st = sd->state.load();
                if (sd->dead || (st != 2 && st != 3) || sd->n < 2) continue;       // Audio liegt noch nicht vollständig im Speicher
                const juce::ScopedLock sl (sd->textLock); if (sd->textFor != want) out.push_back (sd);
            }
    return out;
}

void Document::runText()
{
    auto& th = textThread; LyricEar ear; static const char* langs[] = { "", "auto", "de", "en" };
    while (! th.threadShouldExit())
    {
        const int mode = textMode.load();
        if (wantModel.exchange (false) && lyrics::bestModel() < 0)
        {
            downloading = true; downloadProgress = 0; dirty = true; notify(); juce::String err;
            ear.fetch (0, [&th] { return th.threadShouldExit(); }, [this] (float p) { downloadProgress = p; }, err);
            downloading = false; { const juce::ScopedLock sl (textErrLock); textErr = err; } dirty = true; notify();
        }
        const int m = lyrics::bestModel(); bool worked = false;
        bool halted; { const juce::ScopedLock sl (textErrLock); halted = textErr.isNotEmpty(); }      // nach einem Fehler erst weiter, wenn jemand es noch einmal versucht
        if (mode > 0 && ! halted)
        {
            const juce::String want = juce::String (langs[mode]) + "/" + juce::String (juce::jmax (0, m));
            for (auto& sd : textTodo (want))
            {
                if (th.threadShouldExit() || textMode.load() != mode) break;
                if (sd->fingerprint == 0) sd->fingerprint = lyrics::fingerprint (sd->audio, sd->n, sd->sr);
                bool noVoice; { const juce::ScopedLock sl (sd->textLock); noVoice = sd->voice.empty(); }
                if (noVoice) { auto v = lyrics::singCurve (sd->audio, sd->n, sd->sr); const juce::ScopedLock sl (sd->textLock); sd->voice = std::move (v); }      // für die Figur im Session Director
                // schon einmal gehört (anderes Projekt, neu geöffnet): sofort da, auch ohne Sprachmodell
                std::vector<LyricWord> w; juce::String lang; bool cached = false;
                for (int k = 0; k < 2 && ! cached; ++k) if (k == m || m < 0) cached = lyrics::loadCache (lyrics::cacheFile (sd->fingerprint, langs[mode], k), w, lang);
                if (cached)
                {
                    { const juce::ScopedLock sl (sd->textLock); sd->words = std::move (w); sd->language = lang; sd->textFor = want; }
                    sd->textProgress = 1.0f; sd->textState = SourceData::tDone; worked = true; dirty = true; notify(); continue;
                }
                if (m < 0) { sd->textState = SourceData::tWait; continue; }
                sd->textProgress = 0; sd->textStage = 0; sd->textLeft = -1.0f; sd->textState = SourceData::tListen; dirty = true; notify();
                { const juce::ScopedLock sl (sd->textLock); sd->words.clear(); sd->textFor.clear(); }
                lang = langs[mode]; juce::String err; int shown = -1;
                auto stop = [&] { return th.threadShouldExit() || sd->dead.load() || textMode.load() != mode; };
                const bool ok = ear.hear (lyrics::to16k (sd->audio, sd->n, sd->sr), m, lang, stop,
                    [&] (float p) { sd->textProgress = p; const int v = juce::roundToInt (p * 100.0f); if (v != shown) { shown = v; dirty = true; notify(); } },
                    [&] (const std::vector<LyricWord>& all) { { const juce::ScopedLock sl (sd->textLock); sd->words = all; sd->language = lang; } w = all; dirty = true; notify(); }, err,
                    [&] (int st, float left) { sd->textStage = st; sd->textLeft = left; });
                if (ok) { { const juce::ScopedLock sl (sd->textLock); sd->textFor = want; } sd->textProgress = 1.0f; sd->textState = SourceData::tDone; lyrics::saveCache (lyrics::cacheFile (sd->fingerprint, langs[mode], m), w, lang); }
                else if (stop()) sd->textState = SourceData::tWait;
                else { sd->textState = SourceData::tWait; const juce::ScopedLock sl (textErrLock); textErr = err.isNotEmpty() ? err : kmlang::tr ("Lyrics detection failed.", "Die Texterkennung ist fehlgeschlagen."); }
                worked = true; dirty = true; notify();
                if (! ok) break;
            }
        }
        if (! worked) { ear.close(); th.wait (400); }                  // das Modell bleibt nicht im Speicher liegen
    }
}
} // namespace kmcd

const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return juce::ARADocumentControllerSpecialisation::createARAFactory<kmcd::Document>();
}
#endif
