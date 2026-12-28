#include "CDAra.h"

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
}

Document::~Document()
{
    signalThreadShouldExit();
    notify();
    stopThread (30000);
    const juce::ScopedLock sl (loadLock);
    for (auto& l : loads) delete l.reader;
    loads.clear();
    kmchord::Timeline empty; empty.stamp = ++stampCounter;      // Detector entfernt / Projekt zu: keine alten Akkorde stehen lassen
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
        sd.progress = 0.3f * (float) ((double) (pos + m) / (double) sd.n);
        dirty = true;
    }
    juce::MessageManager::callAsync ([r = ld.reader] { delete r; });
    if (! ok) { sd.state = 4; sd.audio.clear(); dirty = true; return true; }

    // Akkorde erkennen (Mono-Mischung, 10-ms-Raster)
    sd.state = 2;
    std::vector<float> mono ((size_t) sd.n, 0.0f);
    for (int c = 0; c < sd.numCh; ++c)
        for (long long i = 0; i < sd.n; ++i) mono[(size_t) i] += sd.audio[(size_t) c][(size_t) i] / (float) sd.numCh;
    const int hop = juce::jmax (1, juce::roundToInt (sd.sr / 100.0));
    auto res = km::chords::detectOffline (mono.data(), sd.n, sd.sr, hop);
    if (threadShouldExit() || sd.dead) return true;
    sd.chords = std::move (res);
    sd.progress = 1.0f;
    sd.state = 3;
    dirty = true;
    return true;
}

// Akkord-Folge in Projektzeit aus allen Regionen dieses Dokuments
void Document::rebuildTimeline()
{
    kmchord::Timeline tl;
    {
        const juce::ScopedTryReadLock lk (modelLock);
        if (! lk.isLocked()) return;
        dirty = false;
        int total = 0, finished = 0; float prog = 0;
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
                    prog += st == 3 ? 1.0f : (st == 2 ? 0.5f : sd->progress.load());
                    if (tl.trackName.isEmpty())
                        if (const char* nm = seq->getName()) tl.trackName = juce::String::fromUTF8 (nm);
                    if (st != 3) continue;
                    const double ps = region->getStartInPlaybackTime(), pe = ps + region->getDurationInPlaybackTime();
                    const double ms = region->getStartInAudioModificationTime();
                    // Tempoänderung mit Strecken: Region spielt die Quelle schneller/langsamer ab -> Zeiten umrechnen
                    const double md = region->getDurationInAudioModificationTime();
                    const double rate = (pe - ps) > 1e-9 && md > 1e-9 ? md / (pe - ps) : 1.0;
                    int curC = -2; double segStart = 0;
                    const long long f0 = juce::jmax (0LL, (long long) std::floor (ms * 100.0));
                    const long long f1 = juce::jmin ((long long) sd->chords.size(), (long long) std::ceil ((ms + md) * 100.0));
                    for (long long f = f0; f <= f1; ++f)
                    {
                        const int c = f < f1 ? sd->chords[(size_t) f] : -3;
                        const double t = juce::jlimit (ps, pe, ps + (f * 0.01 - ms) / rate);
                        if (c != curC)
                        {
                            if (curC >= 0 && t > segStart) tl.segs.push_back ({ segStart, t, curC });
                            curC = c; segStart = t;
                        }
                    }
                }
        tl.state = total == 0 ? 0 : (finished == total ? 2 : 1);
        tl.progress = total > 0 ? prog / (float) total : 0.0f;
    }
    std::sort (tl.segs.begin(), tl.segs.end(), [] (const kmchord::Segment& a, const kmchord::Segment& b) { return a.start < b.start; });
    for (size_t i = 1; i < tl.segs.size(); ++i)                    // Überlappungen kappen
        if (tl.segs[i].start < tl.segs[i - 1].end) tl.segs[i - 1].end = tl.segs[i].start;
    tl.segs.erase (std::remove_if (tl.segs.begin(), tl.segs.end(), [] (const kmchord::Segment& s) { return s.end - s.start < 0.005; }), tl.segs.end());
    {   // manuelle Korrekturen des Nutzers anwenden
        const juce::ScopedLock sl (ovLock);
        for (auto& o : overrides)
            for (auto& sg : tl.segs)
                if (o.t >= sg.start && o.t < sg.end) { sg.chord = o.chord; sg.manual = true; break; }
    }
    tl.segs.erase (std::remove_if (tl.segs.begin(), tl.segs.end(), [] (const kmchord::Segment& s) { return s.chord < 0 && ! s.manual; }), tl.segs.end());
    {   // gleiche Akkorde direkt hintereinander zusammenfassen
        std::vector<kmchord::Segment> merged;
        for (auto& sg : tl.segs)
        {
            if (! merged.empty() && merged.back().chord == sg.chord && sg.start - merged.back().end < 0.02)
                { merged.back().end = sg.end; merged.back().manual = merged.back().manual || sg.manual; }
            else merged.push_back (sg);
        }
        tl.segs = std::move (merged);
    }
    const uint64_t h = tl.contentHash();
    if (h != lastWritten || tl.state != lastState || tl.state == 1)
    {
        tl.stamp = ++stampCounter;
        if (h == lastWritten && tl.state == lastState) tl.stamp = current.stamp;   // nur Fortschritt
        kmchord::write (tl);
        lastWritten = h; lastState = tl.state;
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
    mo.writeInt (0x4B4D4F56);   // "KMOV"
    mo.writeInt ((int) overrides.size());
    for (auto& o : overrides) { mo.writeDouble (o.t); mo.writeInt (o.chord); }
    return mo.getMemoryBlock();
}

void Document::loadOverrides (const void* data, size_t size)
{
    juce::MemoryInputStream in (data, size, false);
    if (size < 8 || in.readInt() != 0x4B4D4F56) return;
    const int n = in.readInt();
    if (n < 0 || n > 100000) return;
    std::vector<Override> v ((size_t) n);
    for (auto& o : v) { o.t = in.readDouble(); o.chord = in.readInt(); }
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
        const bool worked = doOneLoad();
        if (dirty.load()) rebuildTimeline();
        if (! worked) wait (300);
    }
}
} // namespace kmcd

const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return juce::ARADocumentControllerSpecialisation::createARAFactory<kmcd::Document>();
}
#endif
