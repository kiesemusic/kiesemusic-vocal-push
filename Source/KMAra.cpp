#include "KMAra.h"
#include <mutex>
#include "KMOrt.h"

namespace kmara
{
Diag& diag() { static Diag d; return d; }
void log (const juce::String& line)
{
    static juce::CriticalSection cs;
    const juce::ScopedLock sl (cs);
    auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("KieseMusic").getChildFile ("VocalPush_ARA_Protokoll.txt");
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 300000) f.deleteFile();
    f.appendText (juce::Time::getCurrentTime().toString (true, true) + "  " + line + "\r\n");
}
//==============================================================================
static uint64_t fileStamp (const juce::File& f)
{
    return (uint64_t) f.getSize() * 1000003ull ^ (uint64_t) f.getLastModificationTime().toMilliseconds();
}

void Request::computeHashes()
{
    using namespace km::harmony;
    for (int s = 0; s < kSlots; ++s)
    {
        auto& j = slot[(size_t) s];
        if (! j.on) { j.hash = 0; continue; }
        juce::String k;
        k << "KMH9|" << j.voiceFile.getFullPathName() << "|" << juce::String ((juce::int64) fileStamp (j.voiceFile))
          << "|" << contentFile.getFullPathName() << "|" << juce::String ((juce::int64) contentFile.getSize())
          << "|m" << mode;
        if (mode == modeKey) k << "|k" << keyTonic << (keyMinor ? "m" : "M") << "|i" << j.interval << "|nm" << (j.noteMask & 0xFFF);
        else if (mode == modeBeat) k << "|i" << j.interval << "|ch" << juce::String::toHexString ((juce::int64) chordHash);
        else k << "|o" << j.octave;
        k << "|fe" << juce::roundToInt (feeling * 100.0f) << "|s" << s << "|vk" << km::harmony::voiceKind (j.name.toLowerCase().toStdString()) << "|gv2";
        j.hash = (uint64_t) k.hashCode64();
        if (j.hash == 0) j.hash = 1;
    }
}
} // namespace kmara

#if JucePlugin_Enable_ARA
namespace kmara
{

//==============================================================================
// Festplatten-Zwischenspeicher: einmal Berechnetes bleibt erhalten (auch nach Neustart / beim Zurückdrehen von Einstellungen)
static juce::File cacheDir()
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("KieseMusic").getChildFile ("HarmonyCache");
    // einmalig aufräumen, wenn sich die Berechnung geändert hat (v17.3: nur noch CPU – alte, evtl. stumme GPU-Ergebnisse löschen)
    static std::once_flag once;
    std::call_once (once, [d]
    {
        auto marker = d.getChildFile ("version.txt");
        if (marker.loadFileAsString().trim() != "9")
        {
            for (auto& f : d.findChildFiles (juce::File::findFiles, false, "*.kmh")) f.deleteFile();
            d.createDirectory(); marker.replaceWithText ("9");
        }
    });
    return d;
}
static juce::File cacheFile (const SourceData& sd, uint64_t hash)
{
    juce::String k; k << sd.persistentId << "|" << juce::String ((juce::int64) sd.n) << "|" << juce::String (sd.sr, 1) << "|" << juce::String ((juce::int64) hash);
    return cacheDir().getChildFile (juce::String::toHexString ((juce::int64) k.hashCode64()) + ".kmh");
}
static bool writeCache (const SourceData& sd, const VoiceCache& c)
{
    // komplett stumme Ergebnisse nie dauerhaft speichern (sonst bliebe ein Fehler für immer "fertig")
    float peak = 0.0f; for (float v : c.data) peak = std::max (peak, std::abs (v));
    if (peak < 1.0e-5f) return false;
    auto f = cacheFile (sd, c.hash);
    f.getParentDirectory().createDirectory();
    auto tmp = f.withFileExtension ("tmp");
    {
        juce::FileOutputStream out (tmp);
        if (! out.openedOk()) return false;
        out.setPosition (0); out.truncate();
        out.writeInt (0x434D484C);          // Version 2: Audio + Töne
        out.writeInt64 ((juce::int64) c.data.size());
        out.write (c.data.data(), c.data.size() * sizeof (float));
        out.writeInt64 ((juce::int64) c.notes.size());
        out.write (c.notes.data(), c.notes.size());
        out.flush();
        if (out.getStatus().failed()) return false;
    }
    return tmp.moveFileTo (f);
}
static std::shared_ptr<VoiceCache> readCache (const SourceData& sd, uint64_t hash)
{
    auto f = cacheFile (sd, hash);
    if (! f.existsAsFile()) return nullptr;
    juce::FileInputStream in (f);
    if (! in.openedOk() || in.readInt() != 0x434D484C) return nullptr;
    const auto n = in.readInt64();
    if (n != sd.n) return nullptr;
    auto c = std::make_shared<VoiceCache>();
    c->hash = hash;
    c->data.resize ((size_t) n);
    if (in.read (c->data.data(), (int) (n * (juce::int64) sizeof (float))) != (int) (n * (juce::int64) sizeof (float))) return nullptr;
    const auto nn = in.readInt64();
    if (nn < 0 || nn > n) return nullptr;
    c->notes.resize ((size_t) nn);
    if (nn > 0 && in.read (c->notes.data(), (int) nn) != (int) nn) return nullptr;
    c->valid = n; c->done = true;
    f.setLastAccessTime (juce::Time::getCurrentTime());
    return c;
}
static void trimCacheDir()
{
    auto files = cacheDir().findChildFiles (juce::File::findFiles, false, "*.kmh");
    juce::int64 total = 0; for (auto& f : files) total += f.getSize();
    const juce::int64 limit = (juce::int64) 6 * 1024 * 1024 * 1024;    // max. 6 GB
    if (total <= limit) return;
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastAccessTime() < b.getLastAccessTime(); });
    for (auto& f : files) { if (total <= limit) break; total -= f.getSize(); f.deleteFile(); }
}

//==============================================================================
void Renderer::prepareToPlay (double sampleRate, int maximumSamplesPerBlock, int numChannels,
                              juce::AudioProcessor::ProcessingPrecision precision, AlwaysNonRealtime alwaysNonRealtime)
{
    juce::ARAPlaybackRenderer::prepareToPlay (sampleRate, maximumSamplesPerBlock, numChannels, precision, alwaysNonRealtime);
    sr = sampleRate;
    harm.setSize (2, juce::jmax (1, maximumSamplesPerBlock));
    harm.clear();
}

bool Renderer::processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime,
                             const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept
{
    buffer.clear();
    harm.clear();
    const auto timeInSamples = positionInfo.getTimeInSamples().orFallback (0);
    const bool isPlaying = positionInfo.getIsPlaying();
    playing = isPlaying;
    playheadSeconds = (double) timeInSamples / sr;
    if (! isPlaying) return true;
    const juce::ScopedTryReadLock lk (doc.modelLock);
    if (! lk.isLocked()) return true;
    const double t0 = (double) timeInSamples / sr;
    for (auto* region : getPlaybackRegions())
        Document::mixLead (region, t0, sr, buffer);
    return true;
}

void Document::mixLead (juce::ARAPlaybackRegion* region, double t0, double sr, juce::AudioBuffer<float>& lead) noexcept
{
    auto* src = region->getAudioModification()->getAudioSource<AudioSource>();
    if (src == nullptr) return;
    auto& sd = *src->data;
    if (sd.state.load() != 2 || sd.n < 2) return;
    const int n = lead.getNumSamples(), numCh = lead.getNumChannels();
    const double ps = region->getStartInPlaybackTime(), pe = ps + region->getDurationInPlaybackTime();
    const double ms = region->getStartInAudioModificationTime();
    const int k0 = juce::jlimit (0, n, (int) std::ceil ((ps - t0) * sr));
    const int k1 = juce::jlimit (0, n, (int) std::ceil ((pe - t0) * sr));
    for (int k = k0; k < k1; ++k)
    {
        const double pos = ((t0 + k / sr) - ps + ms) * sd.sr;
        const long long i = (long long) std::floor (pos);
        if (i < 0 || i + 1 >= sd.n) continue;
        const float fr = (float) (pos - (double) i);
        for (int c = 0; c < numCh; ++c)
        {
            const auto& a = sd.audio[(size_t) juce::jmin (c, sd.numCh - 1)];
            lead.getWritePointer (c)[k] += a[(size_t) i] + fr * (a[(size_t) i + 1] - a[(size_t) i]);
        }
    }
}

bool Document::renderHarmony (const std::vector<juce::ARAPlaybackRegion*>* regions, double t0, double sr, int n,
                              float* hl, float* hr, const Mix& mix) noexcept
{
    const juce::ScopedTryReadLock lk (modelLock);
    if (! lk.isLocked()) return false;
    // Regionen dieses Blocks sammeln (ohne Speicher anzufordern)
    struct Reg { SourceData* sd; double ps, pe, ms; std::array<VoiceCache*, km::harmony::kSlots> cur, old; };
    std::array<Reg, 32> regs; int nr = 0;
    auto addRegion = [&] (juce::ARAPlaybackRegion* region)
    {
        if (nr >= (int) regs.size()) return;
        auto* src = region->getAudioModification()->getAudioSource<AudioSource>();
        if (src == nullptr) return;
        auto& sd = *src->data;
        if (sd.state.load() != 2 || sd.n < 2) return;
        Reg r; r.sd = &sd;
        r.ps = region->getStartInPlaybackTime(); r.pe = r.ps + region->getDurationInPlaybackTime(); r.ms = region->getStartInAudioModificationTime();
        if (r.pe < t0 - 0.2 || r.ps > t0 + n / sr + 0.2) return;           // spielt in diesem Block nicht
        for (int s = 0; s < km::harmony::kSlots; ++s)
        {
            r.cur[(size_t) s] = mix.hash[(size_t) s] != 0 ? sd.findRealtime (mix.hash[(size_t) s]) : nullptr;
            r.old[(size_t) s] = mix.fallback[(size_t) s] != 0 ? sd.findRealtime (mix.fallback[(size_t) s]) : nullptr;
        }
        regs[(size_t) nr++] = r;
    };
    if (regions != nullptr) { for (auto* region : *regions) addRegion (region); }
    else if (auto* d = getDocument()) { for (auto* seq : d->getRegionSequences()) for (auto* region : seq->getPlaybackRegions()) addRegion (region); }

    if (mix.noteNow != nullptr)
        for (int s = 0; s < km::harmony::kSlots; ++s)
        {
            int nt = -1;
            for (int ri = 0; ri < nr && nt < 0; ++ri)
            {
                const auto& rg = regs[(size_t) ri];
                if (t0 < rg.ps || t0 >= rg.pe || rg.cur[(size_t) s] == nullptr) continue;
                const auto* c = rg.cur[(size_t) s];
                const long long i = (long long) ((t0 - rg.ps + rg.ms) * rg.sd->sr);
                const long long fr = i / juce::jmax (1, juce::roundToInt (rg.sd->sr / 100.0));
                if (i < c->valid.load (std::memory_order_relaxed) && fr >= 0 && fr < (long long) c->notes.size()) nt = c->notes[(size_t) fr];
            }
            mix.noteNow[s] = nt;
        }
    for (int k = 0; k < n; ++k)
    {
        const double t0k = t0 + k / sr;
        float l = 0, r = 0;
        for (int s = 0; s < km::harmony::kSlots; ++s)
        {
            const float gl = mix.gl[(size_t) s], gr = mix.gr[(size_t) s];
            if ((gl == 0.0f && gr == 0.0f) || (mix.hash[(size_t) s] == 0 && mix.fallback[(size_t) s] == 0)) continue;
            auto& hum = mix.readers[s];
            float& xw = mix.xfade[s];
            // Kompression pro Stimme: Stimme 20 ms voraus lesen, der Kompressor gibt sie zeitrichtig zurück
            const double t = t0k + (mix.comps != nullptr ? mix.comps[s].lookahead() / sr : 0.0);
            // HUMANIZE: Leseversatz dieser Stimme (in Abspiel-Samples)
            const double off = hum.next (mix.humanize, sr, std::abs (hum.lastValue));
            float v = 0.0f; bool haveNew = false;
            float vNew = 0.0f, vOld = 0.0f; bool anyOld = false;
            for (int ri = 0; ri < nr; ++ri)
            {
                const auto& rg = regs[(size_t) ri];
                if (t < rg.ps || t >= rg.pe) continue;
                const double pos = (t - rg.ps + rg.ms) * rg.sd->sr + off * rg.sd->sr / sr;
                const long long i = (long long) std::floor (pos);
                if (i < 0 || i + 1 >= rg.sd->n) continue;
                const float fr = (float) (pos - (double) i);
                if (auto* c = rg.cur[(size_t) s]; c != nullptr && i + 1 < c->valid.load (std::memory_order_relaxed))
                    { vNew += c->data[(size_t) i] + fr * (c->data[(size_t) i + 1] - c->data[(size_t) i]); haveNew = true; }
                if (auto* c = rg.old[(size_t) s]; c != nullptr && i + 1 < c->valid.load (std::memory_order_relaxed))
                    { vOld += c->data[(size_t) i] + fr * (c->data[(size_t) i + 1] - c->data[(size_t) i]); anyOld = true; }
            }
            // weich von der alten auf die neue Berechnung wechseln, sobald die neue an dieser Stelle fertig ist
            const float target = haveNew || ! anyOld ? 1.0f : 0.0f;
            xw += (target - xw) * 0.002f;
            v = vNew * xw + vOld * (1.0f - xw);
            hum.lastValue = v;
            if (mix.comps != nullptr) v = mix.comps[s].process (v, mix.compression);
            if (mix.wide[(size_t) s] && mix.doublers != nullptr)
            {   // Stadionchor: immer mit breitem Doubler
                double dl = v * gl, dr = v * gr;
                mix.doublers[s].process (dl, dr, 2, 1.0);
                l += (float) dl; r += (float) dr;
            }
            else { l += v * gl; r += v * gr; }
        }
        hl[k] = l; hr[k] = r;
    }
    return true;
}

std::vector<juce::ARAPlaybackRegion*> Document::allRegions()
{
    std::vector<juce::ARAPlaybackRegion*> v;
    if (auto* d = getDocument())
        for (auto* seq : d->getRegionSequences())
            for (auto* region : seq->getPlaybackRegions()) v.push_back (region);
    return v;
}

//==============================================================================
Document::Document (const ARA::PlugIn::PlugInEntry* entry, const ARA::ARADocumentControllerHostInstance* instance)
    : juce::ARADocumentControllerSpecialisation (entry, instance), juce::Thread ("KM Harmony ARA")
{
    ++diag().documents;
    log ("ARA-Dokument vom Host erzeugt");
    startThread (juce::Thread::Priority::low);
}

Document::~Document()
{
    signalThreadShouldExit();
    notify();
    stopThread (60000);
    const juce::ScopedLock sl (loadLock);
    for (auto& l : loads) delete l.reader;
    loads.clear();
}

void Document::startLoading (AudioSource* src)
{
    auto sd = src->data;
    const int st = sd->state.load();
    if (st == 1 || st == 2) return;
    const char* nm = src->getName();
    sd->name = nm != nullptr ? juce::String::fromUTF8 (nm) : juce::String ("Aufnahme");
    sd->persistentId = juce::String::fromUTF8 (src->getPersistentID().c_str());
    sd->sr = src->getSampleRate();
    sd->n = (long long) src->getSampleCount();
    sd->numCh = juce::jmax (1, (int) src->getChannelCount());
    sd->loadProgress = 0;
    sd->state = 1;
    const juce::ScopedLock sl (loadLock);
    loads.push_back ({ sd, new juce::ARAAudioSourceReader (src) });
    notify();
}

void Document::didEnableAudioSourceSamplesAccess (juce::ARAAudioSource* src, bool enable)
{
    if (enable) if (auto* s = dynamic_cast<AudioSource*> (src)) startLoading (s);
}

void Document::didUpdateAudioSourceProperties (juce::ARAAudioSource* src)
{
    auto* s = dynamic_cast<AudioSource*> (src);
    if (s == nullptr) return;
    auto& sd = *s->data;
    if ((long long) src->getSampleCount() != sd.n || src->getSampleRate() != sd.sr)
        doUpdateAudioSourceContent (src, juce::ARAContentUpdateScopes::samplesAreAffected());
}

void Document::doUpdateAudioSourceContent (juce::ARAAudioSource* src, juce::ARAContentUpdateScopes scope)
{
    if (! scope.affectSamples()) return;
    auto* s = dynamic_cast<AudioSource*> (src);
    if (s == nullptr) return;
    {   // Aufnahme hat sich geändert: alles dazu neu
        const juce::ScopedWriteLock wl (modelLock);
        s->data->dead = true;
        s->data = std::make_shared<SourceData>();
    }
    if (src->isSampleAccessEnabled()) startLoading (s);
}

//------------------------------------------------------------------------------
void Document::setRequest (const void* instance, const Request& req, const std::vector<std::shared_ptr<SourceData>>& sources)
{
    const juce::ScopedLock sl (reqLock);
    auto& in = instances[instance];
    bool changed = in.sources.size() != sources.size();
    for (size_t i = 0; ! changed && i < sources.size(); ++i) changed = in.sources[i] != sources[i];
    for (int s = 0; ! changed && s < km::harmony::kSlots; ++s) changed = in.req.slot[(size_t) s].hash != req.slot[(size_t) s].hash;
    in.req = req; in.sources = sources;
    if (changed) { ++generation; notify(); }
}

void Document::removeRequest (const void* instance)
{
    const juce::ScopedLock sl (reqLock);
    instances.erase (instance);
    ++generation;
}

bool Document::isWanted (const SourceData* sd, uint64_t hash)
{
    const juce::ScopedLock sl (reqLock);
    for (auto& kv : instances)
    {
        bool hasSource = false;
        for (auto& s : kv.second.sources) hasSource = hasSource || s.get() == sd;
        if (! hasSource) continue;
        for (auto& j : kv.second.req.slot) if (j.on && j.hash == hash) return true;
        for (auto k : kv.second.req.keep) if (k != 0 && k == hash) return true;
    }
    return false;
}

//------------------------------------------------------------------------------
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
        sd.loadProgress = (float) ((double) (pos + m) / (double) sd.n);
    }
    sd.state = ok ? 2 : 3;
    if (! ok) sd.audio.clear();
    // Reader gehört zum Message-Thread
    juce::MessageManager::callAsync ([r = ld.reader] { delete r; });
    if (ok) ++generation;
    return true;
}

void Document::collectGarbage()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    graveyard.erase (std::remove_if (graveyard.begin(), graveyard.end(), [now] (const Grave& g) { return now - g.t > 15.0; }), graveyard.end());
    std::vector<std::shared_ptr<SourceData>> all;
    {
        const juce::ScopedLock sl (reqLock);
        for (auto& kv : instances) for (auto& s : kv.second.sources) if (std::find (all.begin(), all.end(), s) == all.end()) all.push_back (s);
    }
    for (auto& sd : all)
    {
        std::vector<std::shared_ptr<VoiceCache>> list, drop;
        {
            const juce::SpinLock::ScopedLockType sl (sd->lock);
            list = sd->caches;
        }
        for (auto& c : list)
        {
            if (isWanted (sd.get(), c->hash)) { c->unwantedSince = 0; continue; }
            if (c->unwantedSince <= 0) c->unwantedSince = now;
            else if (now - c->unwantedSince > 180.0) drop.push_back (c);    // 3 Minuten aufheben: schnelles Wieder-Einschalten
        }
        for (auto& c : drop)
        {
            const juce::SpinLock::ScopedLockType sl (sd->lock);
            sd->caches.erase (std::remove (sd->caches.begin(), sd->caches.end(), c), sd->caches.end());
            graveyard.push_back ({ c, now });
        }
    }
}

bool Document::doOneJob()
{
    std::vector<Inst> insts;
    {
        const juce::ScopedLock sl (reqLock);
        for (auto& kv : instances) insts.push_back (kv.second);
    }
    for (auto& inst : insts)
    {
        const auto& req = inst.req;
        if (! req.anyOn()) continue;
        for (auto& sdp : inst.sources)
        {
            auto& sd = *sdp;
            if (sd.dead || sd.state.load() != 2) continue;
            std::vector<int> missing;
            std::array<std::shared_ptr<VoiceCache>, km::harmony::kSlots> existing {};
            for (int s = 0; s < km::harmony::kSlots; ++s)
            {
                const auto& j = req.slot[(size_t) s];
                if (! j.on) continue;
                auto c = sd.find (j.hash);
                if (c != nullptr && c->done) continue;
                if (c == nullptr)
                {
                    if (auto dc = readCache (sd, j.hash))           // schon mal berechnet?
                    {
                        const juce::SpinLock::ScopedLockType sl (sd.lock);
                        sd.caches.push_back (dc);
                        continue;
                    }
                }
                existing[(size_t) s] = c;                           // angefangene Berechnung wird fortgesetzt
                missing.push_back (s);
            }
            if (missing.empty()) continue;

            // --- neue Berechnung starten
            const double t0 = juce::Time::getMillisecondCounterHiRes() * 0.001;
            juce::StringArray names; for (int s : missing) names.add (req.slot[(size_t) s].name);
            {
                const juce::ScopedLock sl (jobLock);
                current = Current();
                current.sd = &sd; current.phase = Status::loadingModels; current.started = t0;
                current.what = names.joinIntoString (", ");
                for (int s : missing) current.hashes.push_back (req.slot[(size_t) s].hash);
            }
            km::OfflineHarmonyJob job;
            juce::String err;
            job.content = kmort::cachedContent (req.contentFile, err);
            for (int s : missing)
                if (job.content) { job.voices[(size_t) s] = kmort::cachedVoice (req.slot[(size_t) s].voiceFile, err); if (! job.voices[(size_t) s]) break; }
            bool modelsOk = job.content != nullptr;
            for (int s : missing) modelsOk = modelsOk && job.voices[(size_t) s] != nullptr;
            if (! modelsOk)
            {
                {
                    const juce::ScopedLock sl (jobLock);
                    lastError = err.isNotEmpty() ? err : juce::String ("KI-Modelle konnten nicht geladen werden");
                    current = Current();
                }
                wait (5000);                       // nicht im Kreis drehen
                return true;
            }
            { const juce::ScopedLock sl (jobLock); lastError.clear(); }
            std::array<std::shared_ptr<VoiceCache>, km::harmony::kSlots> caches {};
            for (int s : missing)
            {
                auto c = existing[(size_t) s];
                if (c == nullptr)
                {
                    c = std::make_shared<VoiceCache>();
                    c->hash = req.slot[(size_t) s].hash;
                    c->data.assign ((size_t) sd.n, 0.0f);
                    c->notes.assign ((size_t) (sd.n / juce::jmax (1, juce::roundToInt (sd.sr / 100.0)) + 2), (int8_t) -1);
                    const juce::SpinLock::ScopedLockType sl (sd.lock);
                    sd.caches.push_back (c);
                }
                else job.writeFrom[(size_t) s] = std::max (0LL, c->valid.load() - (long long) (0.05 * sd.sr));
                caches[(size_t) s] = c;
                job.out[(size_t) s] = c->data.data();
                job.notesOut[(size_t) s] = &c->notes;
            }
            job.params.mode = req.mode; job.params.keyTonic = req.keyTonic; job.params.keyMinor = req.keyMinor;
            job.params.feeling = req.feeling; job.params.humanize = 0.0f;
            for (int s : missing)
            {
                auto& ps = job.params.slot[(size_t) s];
                ps.on = true; ps.kind = km::harmony::voiceKind (req.slot[(size_t) s].name.toLowerCase().toStdString()); ps.octave = req.slot[(size_t) s].octave; ps.interval = req.slot[(size_t) s].interval; ps.noteMask = req.slot[(size_t) s].noteMask;
            }
            if (req.mode == km::harmony::modeBeat && req.chords != nullptr)
            {   // Akkord pro 10-ms-Bild dieser Aufnahme (Projektzeit = Quellzeit + Versatz der Region)
                const int hopS = juce::jmax (1, (int) std::lround (sd.sr / 100.0));
                const long long frames = sd.n / hopS + 2;
                const double off = sd.songOffset.load();
                job.chords.assign ((size_t) frames, (int16_t) -1);
                for (long long f = 0; f < frames; ++f) job.chords[(size_t) f] = (int16_t) req.chords->at (off + (double) (f * hopS) / sd.sr);
            }
            std::atomic<bool> cancel { false };
            int gen = generation.load();
            job.cancel = &cancel;
            job.progress = [&] (long long valid)
            {
                for (int s : missing) caches[(size_t) s]->valid = std::max (caches[(size_t) s]->valid.load(), valid);
                {
                    const juce::ScopedLock sl (jobLock);
                    current.phase = Status::computing;
                    current.progress = (float) ((double) valid / (double) juce::jmax (1LL, sd.n));
                }
                if (threadShouldExit() || sd.dead) { cancel = true; return; }
                if (generation.load() != gen)
                {
                    gen = generation.load();
                    bool any = false;
                    for (int s : missing) any = any || isWanted (&sd, caches[(size_t) s]->hash);
                    if (! any) cancel = true;
                }
            };
            std::vector<const float*> in; for (auto& ch : sd.audio) in.push_back (ch.data());
            const bool ok = job.run (in.data(), sd.numCh, sd.n, sd.sr);
            if (ok)
            {
                for (int s : missing) { caches[(size_t) s]->valid = sd.n; caches[(size_t) s]->done = true; }
                for (int s : missing) writeCache (sd, *caches[(size_t) s]);
                const double el = juce::Time::getMillisecondCounterHiRes() * 0.001 - t0;
                const double work = (double) sd.n / sd.sr * (double) missing.size();
                if (el > 0.1) throughput = throughput <= 0 ? work / el : 0.6 * throughput + 0.4 * work / el;
            }
            // abgebrochen: das bisher Berechnete bleibt erhalten und wird später fortgesetzt
            {
                const juce::ScopedLock sl (jobLock);
                current = Current();
            }
            return true;
        }
    }
    return false;
}

void Document::run()
{
    trimCacheDir();
    while (! threadShouldExit())
    {
        bool worked = doOneLoad();
        if (! worked) worked = doOneJob();
        collectGarbage();
        if (! worked) wait (250);
    }
}

//------------------------------------------------------------------------------
static juce::String timeText (double s)
{
    if (s < 0) return {};
    const int t = juce::roundToInt (s);
    return t >= 60 ? juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2) + " min" : juce::String (juce::jmax (1, t)) + " s";
}

Status Document::makeStatus (const Request& req, const std::vector<juce::ARAPlaybackRegion*>& regions, double playhead, bool playing)
{
    using namespace km::harmony;
    Status st;
    st.bound = true;
    st.playhead = playing ? playhead : -1.0;
    for (auto& d : st.slotDone) d = -1.0f;
    Current cur; juce::String err;
    { const juce::ScopedLock sl (jobLock); cur = current; err = lastError; }

    std::vector<std::shared_ptr<SourceData>> sources;
    bool first = true;
    for (auto* r : regions)
    {
        auto* src = r->getAudioModification()->getAudioSource<AudioSource>();
        if (src == nullptr) continue;
        auto sd = src->data;
        if (std::find (sources.begin(), sources.end(), sd) == sources.end()) sources.push_back (sd);
        RegionStatus rs;
        rs.start = r->getStartInPlaybackTime(); rs.end = rs.start + r->getDurationInPlaybackTime();
        const char* nm = r->getName();
        rs.name = nm != nullptr && *nm != 0 ? juce::String::fromUTF8 (nm) : sd->name;
        rs.audioState = sd->state.load();
        rs.working = cur.sd == sd.get();
        // Anteil des Regionsbereichs, der für ALLE eingeschalteten Stimmen fertig ist
        const double ms = r->getStartInAudioModificationTime(), md = r->getDurationInAudioModificationTime();
        const long long a = (long long) (ms * sd->sr), b = (long long) ((ms + md) * sd->sr);
        float done = req.anyOn() ? 1.0f : 0.0f;
        for (auto& j : req.slot)
        {
            if (! j.on) continue;
            auto c = sd->find (j.hash);
            const long long v = c ? c->valid.load() : 0;
            done = std::min (done, b > a ? (float) juce::jlimit (0.0, 1.0, (double) (v - a) / (double) (b - a)) : 1.0f);
        }
        rs.done = rs.audioState == 2 ? done : 0.0f;
        if (first) { st.songStart = rs.start; st.songEnd = rs.end; first = false; }
        st.songStart = std::min (st.songStart, rs.start); st.songEnd = std::max (st.songEnd, rs.end);
        st.regions.push_back (rs);
    }

    // Fortschritt pro Stimme und gesamt
    double totalWork = 0, doneWork = 0;
    int readingIdx = -1, waitingIdx = -1;
    for (int i = 0; i < (int) sources.size(); ++i)
    {
        if (sources[(size_t) i]->state.load() == 1 && readingIdx < 0) readingIdx = i;
        if ((sources[(size_t) i]->state.load() == 0 || sources[(size_t) i]->state.load() == 3) && waitingIdx < 0) waitingIdx = i;
    }
    for (int s = 0; s < kSlots; ++s)
    {
        const auto& j = req.slot[(size_t) s];
        if (! j.on) continue;
        double sum = 0, tot = 0;
        for (auto& sd : sources)
        {
            const double len = (double) juce::jmax (1LL, sd->n) / juce::jmax (1.0, sd->sr);
            auto c = sd->state.load() == 2 ? sd->find (j.hash) : nullptr;
            const double f = c ? (double) c->valid.load() / (double) juce::jmax (1LL, sd->n) : 0.0;
            sum += f * len; tot += len;
        }
        st.slotDone[(size_t) s] = tot > 0 ? (float) (sum / tot) : 0.0f;
        doneWork += sum; totalWork += tot;
    }
    st.overall = totalWork > 0 ? (float) (doneWork / totalWork) : 0.0f;
    if (throughput > 0 && totalWork > doneWork) st.etaSeconds = (totalWork - doneWork) / throughput;

    if (! req.anyOn())
    {
        st.phase = Status::noVoices;
        st.activity = kmlang::tr ("No voice switched on", "Keine Stimme eingeschaltet");
        st.detail = kmlang::tr ("Click the name of a voice below – it will then be rendered in the background.", "Unten auf den Namen einer Stimme klicken – dann wird sie im Hintergrund berechnet.");
    }
    else if (st.regions.empty())
    {
        st.phase = Status::noAudio;
        st.activity = kmlang::tr ("No recording on this track", "Keine Aufnahme auf dieser Spur");
        st.detail = kmlang::tr ("The plugin renders the vocal items of the track it sits on as an ARA effect.", "Das Plugin berechnet die Gesangs-Items der Spur, auf der es als ARA-Effekt liegt.");
    }
    else if (readingIdx >= 0)
    {
        auto& sd = *sources[(size_t) readingIdx];
        st.phase = Status::readingAudio;
        st.activity = kmlang::tr ("Reading recording: ", "Lese Aufnahme: ") + sd.name + "  " + juce::String (juce::roundToInt (sd.loadProgress.load() * 100.0f)) + " %";
        st.detail = kmlang::tr ("The vocal track is being loaded from the project into the plugin.", "Die Gesangsspur wird aus dem Projekt in das Plugin geladen.");
    }
    else if (cur.sd != nullptr)
    {
        juce::String srcName; for (auto& sd : sources) if (sd.get() == cur.sd) srcName = sd->name;
        if (cur.phase == Status::loadingModels)
        {
            st.phase = Status::loadingModels;
            st.activity = kmlang::tr ("Loading AI voices: ", "Lade KI-Stimmen: ") + cur.what + juce::String::fromUTF8 (" …");
            st.detail = kmlang::tr ("The first time takes a few seconds.", "Beim ersten Mal dauert das einige Sekunden.");
        }
        else
        {
            st.phase = Status::computing;
            st.activity = kmlang::tr ("Rendering ", "Berechne ") + cur.what + "  " + juce::String (juce::roundToInt (cur.progress * 100.0f)) + " %";
            st.detail = (srcName.isNotEmpty() ? kmlang::tr ("Recording: ", "Aufnahme: ") + srcName + "   ·   " : juce::String())
                      + (st.etaSeconds > 0 ? kmlang::tr ("approx. ", "noch ca. ") + timeText (st.etaSeconds) + "   ·   " : juce::String())
                      + kmlang::tr ("Finished parts are audible right away.", "Fertige Teile sind sofort hörbar.");
        }
    }
    else if (st.overall >= 0.999f)
    {
        st.phase = Status::ready;
        st.activity = kmlang::tr ("✓ All rendered – harmonies ready", "✓ Alles berechnet – Harmonien bereit");
        st.detail = kmlang::tr ("Level, stereo position, solo and HUMANIZE work instantly. Key, interval, octave or FEELING = re-render.", "Lautstärke, Stereoposition, Solo und MENSCHLICH wirken sofort. Tonart, Intervall, Oktave oder GEFÜHL = neu berechnen.");
    }
    else if (err.isNotEmpty())
    {
        st.phase = Status::error;
        st.activity = kmlang::tr ("Rendering error", "Fehler beim Berechnen");
        st.detail = err;
    }
    else if (waitingIdx >= 0)
    {
        st.phase = Status::readingAudio;
        st.activity = kmlang::tr ("Waiting for the recording from the project …", "Warte auf die Aufnahme vom Projekt …");
        st.detail = sources[(size_t) waitingIdx]->state.load() == 3 ? kmlang::tr ("Reading failed – will retry the next time the DAW releases it.", "Lesen fehlgeschlagen – wird beim nächsten Freigeben erneut versucht.")
                                                                    : kmlang::tr ("The DAW will release the recording in a moment.", "Die DAW gibt die Aufnahme gleich frei.");
    }
    else
    {
        st.phase = Status::idle;
        st.activity = kmlang::tr ("Starting in a moment …", "Startet gleich …");
        st.detail = {};
    }
    return st;
}
} // namespace kmara

const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    if (kmara::diag().factory++ == 0) kmara::log ("Host fragt ARA-Factory an");
    return juce::ARADocumentControllerSpecialisation::createARAFactory<kmara::Document>();
}
#endif
