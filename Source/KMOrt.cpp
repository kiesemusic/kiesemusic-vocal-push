#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif
#include "KMOrt.h"
#include <map>

#if KM_HAS_ORT
 #include <onnxruntime_c_api.h>

namespace kmort
{
namespace
{
    const OrtApi* api = nullptr;
    OrtEnv* env = nullptr;
    void* libHandle = nullptr;
    std::mutex initMx;
    // v20.8: Auf manchen Rechnern (z. B. Intel i9-14900KF) stürzt die KI-Bibliothek ab, wenn mehrere Modelle GLEICHZEITIG
    // rechnen, geladen oder freigegeben werden. Darum läuft das im ganzen Plugin streng nacheinander – dafür bekommt
    // das jeweils rechnende Modell mehr Prozessorkerne.
    std::mutex ortMx;
    // Grafikkarte (Windows: DirectML) – Funktion wird aus der Runtime geholt, wenn vorhanden
    using AppendDml = OrtStatus* (ORT_API_CALL*) (OrtSessionOptions*, int);
    AppendDml appendDml = nullptr;
    std::atomic<bool> gpuInUse { false }, wantGpu { true };
    std::atomic<int> cpuThreads { 1 };
    std::atomic<int> powerLevel { 1 };
    juce::String loadedFrom;

    void* openLib (const juce::File& f, juce::String& err)
    {
       #if JUCE_WINDOWS
        // abhängige DLLs (DirectML.dll) im selben Ordner suchen
        HMODULE h = LoadLibraryExW (f.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (h == nullptr) err = f.getFileName() + " laesst sich nicht laden (Fehler " + juce::String ((int) GetLastError()) + ")";
        return (void*) h;
       #else
        auto* l = new juce::DynamicLibrary();
        if (! l->open (f.getFullPathName())) { delete l; err = f.getFileName() + " laesst sich nicht laden"; return nullptr; }
        return (void*) l;
       #endif
    }
    void* libFunction (void* h, const char* name)
    {
       #if JUCE_WINDOWS
        return (void*) GetProcAddress ((HMODULE) h, name);
       #else
        return ((juce::DynamicLibrary*) h)->getFunction (name);
       #endif
    }
    void closeLib (void* h)
    {
       #if JUCE_WINDOWS
        FreeLibrary ((HMODULE) h);
       #else
        delete (juce::DynamicLibrary*) h;
       #endif
    }
    juce::String initError;
    bool tried = false;

    juce::String takeError (OrtStatus* st)
    {
        if (st == nullptr) return {};
        juce::String msg (api->GetErrorMessage (st));
        api->ReleaseStatus (st);
        return msg;
    }

    juce::Array<juce::File> candidates()
    {
        juce::Array<juce::File> c;
        const auto bin = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        auto dir = bin.isDirectory() ? bin : bin.getParentDirectory();
       #if JUCE_WINDOWS
        c.add (dir.getChildFile ("kmonnxruntime.dll"));       // mit Grafikkarten-Unterstützung (DirectML)
        c.add (dir.getChildFile ("kmonnxruntime_cpu.dll"));   // Rückfall: nur Prozessor
        c.add (dir.getChildFile ("onnxruntime.dll"));
       #elif JUCE_MAC
        // VST3/AU: …/Contents/MacOS/<binary>  -> Runtime liegt daneben oder unter Frameworks/Resources
        for (auto d : { dir, dir.getSiblingFile ("Frameworks"), dir.getSiblingFile ("Resources") })
            for (auto f : d.findChildFiles (juce::File::findFiles, false, "lib*onnxruntime*.dylib"))
                c.add (f);
       #else
        for (auto f : dir.findChildFiles (juce::File::findFiles, false, "libonnxruntime*.so*")) c.add (f);
       #endif
        return c;
    }

    struct Session
    {
        OrtSession* s = nullptr;
        OrtMemoryInfo* mem = nullptr;
        ~Session()
        {
            if (s) { const std::lock_guard<std::mutex> lk (ortMx); api->ReleaseSession (s); }
            if (mem) api->ReleaseMemoryInfo (mem);
        }
        OrtSessionOptions* makeOptions (bool gpu)
        {
            OrtSessionOptions* so = nullptr;
            if (takeError (api->CreateSessionOptions (&so)).isNotEmpty()) return nullptr;
            const int phys = juce::SystemStats::getNumPhysicalCpus() > 0 ? juce::SystemStats::getNumPhysicalCpus() : juce::SystemStats::getNumCpus() / 2;
            const int want = powerLevel.load() <= 0 ? 2 : (powerLevel.load() == 1 ? 4 : 8);   // KI-TEMPO: SCHONEND / NORMAL / SCHNELL
            const int threads = juce::jlimit (1, want, phys);
            cpuThreads = threads;
            api->SetIntraOpNumThreads (so, threads);
            api->SetInterOpNumThreads (so, 1);
            api->AddSessionConfigEntry (so, "session.intra_op.allow_spinning", "0");   // DAW nicht ausbremsen
            api->SetSessionGraphOptimizationLevel (so, ORT_ENABLE_EXTENDED);   // schonenderes Laden (weniger Umbau des Modells im Speicher)
            if (gpu)
            {
                api->DisableMemPattern (so);
                api->SetSessionExecutionMode (so, ORT_SEQUENTIAL);
                if (takeError (appendDml (so, 0)).isNotEmpty()) { api->ReleaseSessionOptions (so); return nullptr; }
            }
            return so;
        }
        bool open (const juce::File& f, juce::String& err)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                const bool gpu = pass == 0;
                if (gpu && (appendDml == nullptr || ! wantGpu.load())) continue;
                OrtSessionOptions* so = makeOptions (gpu);
                if (so == nullptr) continue;
               #if JUCE_WINDOWS
                const juce::String path = f.getFullPathName();
                OrtStatus* st = nullptr;
                { const std::lock_guard<std::mutex> lk (ortMx); st = api->CreateSession (env, path.toWideCharPointer(), so, &s); }
               #else
                OrtStatus* st = nullptr;
                { const std::lock_guard<std::mutex> lk (ortMx); st = api->CreateSession (env, f.getFullPathName().toRawUTF8(), so, &s); }
               #endif
                api->ReleaseSessionOptions (so);
                if (auto e = takeError (st); e.isNotEmpty()) { err = e; s = nullptr; continue; }
                usesGpu = gpu; if (gpu) gpuInUse = true;
                break;
            }
            if (s == nullptr) return false;
            if (auto e = takeError (api->CreateCpuMemoryInfo (OrtArenaAllocator, OrtMemTypeDefault, &mem)); e.isNotEmpty()) { err = e; return false; }
            return true;
        }
        bool usesGpu = false;
        OrtValue* tensor (void* data, size_t bytes, const int64_t* shape, size_t dims, ONNXTensorElementDataType t)
        {
            OrtValue* v = nullptr;
            if (takeError (api->CreateTensorWithDataAsOrtValue (mem, data, bytes, shape, dims, t, &v)).isNotEmpty()) return nullptr;
            return v;
        }
    };

    // Ausgabe-Tensor in einen Vektor kopieren; gibt die Dimensionen zurück
    bool fetch (OrtValue* out, std::vector<float>& dst, std::vector<int64_t>& dims)
    {
        OrtTensorTypeAndShapeInfo* info = nullptr;
        if (takeError (api->GetTensorTypeAndShape (out, &info)).isNotEmpty()) return false;
        size_t nd = 0; api->GetDimensionsCount (info, &nd);
        dims.assign (nd, 0); api->GetDimensions (info, dims.data(), nd);
        size_t count = 0; api->GetTensorShapeElementCount (info, &count);
        api->ReleaseTensorTypeAndShapeInfo (info);
        float* p = nullptr;
        if (takeError (api->GetTensorMutableData (out, (void**) &p)).isNotEmpty() || p == nullptr) return false;
        dst.assign (p, p + count);
        return true;
    }

    // Ein Modell-Objekt wird von mehreren Threads geteilt (ARA-Hintergrund + Live-Engine jeder Instanz):
    // Aufrufe nacheinander, und keine Zwischenwerte als Member (sonst Speicherbeschädigung)
    struct OrtContentModel : km::ContentModel
    {
        Session sess;
        std::mutex runMx;
        bool run (const float* wav16k, int n, std::vector<float>& feats, int& t) override
        {
            const std::lock_guard<std::mutex> lk (ortMx);   // im ganzen Plugin immer nur ein Modell gleichzeitig
            std::vector<int64_t> dims;
            int64_t shape[2] = { 1, n };
            OrtValue* in = sess.tensor ((void*) wav16k, (size_t) n * sizeof (float), shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT);
            if (! in) return false;
            const char* inNames[] = { "wav16k" }; const char* outNames[] = { "feats" };
            OrtValue* out = nullptr;
            auto e = takeError (api->Run (sess.s, nullptr, inNames, &in, 1, outNames, 1, &out));
            api->ReleaseValue (in);
            if (e.isNotEmpty() || ! out) return false;
            const bool ok = fetch (out, feats, dims);
            api->ReleaseValue (out);
            if (! ok || dims.size() < 3) return false;
            t = (int) dims[1];
            return true;
        }
    };

    struct OrtVoiceModel : km::VoiceModel
    {
        Session sess;
        std::mutex runMx;
        bool run (const float* phone, int T, const int64_t* pitch, const float* nsff0, const float* rnd, std::vector<float>& audio) override
        {
            const std::lock_guard<std::mutex> lk (ortMx);   // im ganzen Plugin immer nur ein Modell gleichzeitig
            std::vector<int64_t> dims;
            int64_t sPhone[3] = { 1, T, 768 }, sLen[1] = { 1 }, sT[2] = { 1, T }, sSid[1] = { 1 }, sRnd[3] = { 1, 192, T };
            int64_t len = T, sid = 0;
            OrtValue* in[6] = {
                sess.tensor ((void*) phone, (size_t) T * 768 * sizeof (float), sPhone, 3, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT),
                sess.tensor (&len, sizeof (int64_t), sLen, 1, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64),
                sess.tensor ((void*) pitch, (size_t) T * sizeof (int64_t), sT, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64),
                sess.tensor ((void*) nsff0, (size_t) T * sizeof (float), sT, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT),
                sess.tensor (&sid, sizeof (int64_t), sSid, 1, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64),
                sess.tensor ((void*) rnd, (size_t) 192 * T * sizeof (float), sRnd, 3, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) };
            bool okIn = true; for (auto* v : in) okIn = okIn && v != nullptr;
            OrtValue* out = nullptr;
            juce::String e;
            if (okIn)
            {
                const char* inNames[] = { "phone", "phone_lengths", "pitch", "nsff0", "sid", "rnd" };
                const char* outNames[] = { "audio" };
                e = takeError (api->Run (sess.s, nullptr, inNames, in, 6, outNames, 1, &out));
            }
            for (auto* v : in) if (v) api->ReleaseValue (v);
            if (! okIn || e.isNotEmpty() || ! out) return false;
            const bool ok = fetch (out, audio, dims);
            api->ReleaseValue (out);
            return ok;
        }
    };
}

bool ensureRuntime (juce::String& error)
{
    std::lock_guard<std::mutex> lk (initMx);
    if (api != nullptr && env != nullptr) return true;
    if (tried) { error = initError; return false; }
    tried = true;
    juce::StringArray problems;
    for (auto& f : candidates())
    {
        if (! f.existsAsFile()) continue;
        juce::String e;
        void* h = openLib (f, e);
        if (h == nullptr) { problems.add (e); continue; }
        using GetBase = const OrtApiBase* (ORT_API_CALL*) (void);
        auto fn = (GetBase) libFunction (h, "OrtGetApiBase");
        const OrtApiBase* base = fn != nullptr ? fn() : nullptr;
        api = base != nullptr ? base->GetApi (ORT_API_VERSION) : nullptr;
        if (api == nullptr) { problems.add (f.getFileName() + ": zu alt"); closeLib (h); continue; }
        if (auto er = takeError (api->CreateEnv (ORT_LOGGING_LEVEL_ERROR, "kmvocalpush", &env)); er.isNotEmpty()) { problems.add (er); api = nullptr; closeLib (h); continue; }
        libHandle = h;
        appendDml = (AppendDml) libFunction (h, "OrtSessionOptionsAppendExecutionProvider_DML");
        loadedFrom = f.getFileName();
        return true;
    }
    juce::StringArray tried2;
    for (auto& f : candidates()) tried2.add (f.getFullPathName() + (f.existsAsFile() ? "" : " (fehlt)"));
    initError = "KI-Laufzeit nicht geladen. " + problems.joinIntoString ("; ") + " Gesucht: " + tried2.joinIntoString (" | ");
    error = initError;
    return false;
}

void setPreferGpu (bool gpu) { wantGpu = gpu; gpuInUse = false; }
void setCpuPower (int level) { powerLevel = juce::jlimit (0, 2, level); }
int cpuPower() { return powerLevel.load(); }
bool preferGpu() { return wantGpu.load(); }
bool gpuAvailable() { return appendDml != nullptr; }

juce::String backendInfo()
{
    if (api == nullptr) return "-";
    return gpuInUse ? juce::String ("GRAFIKKARTE") : "CPU " + juce::String (cpuThreads.load()) + " Kerne";
}

bool runtimeAvailable() { return api != nullptr && env != nullptr; }

std::shared_ptr<km::ContentModel> loadContent (const juce::File& onnx, juce::String& error)
{
    if (! ensureRuntime (error)) return nullptr;
    auto m = std::make_shared<OrtContentModel>();
    if (! m->sess.open (onnx, error)) return nullptr;
    return m;
}

std::shared_ptr<km::VoiceModel> loadVoice (const juce::File& onnx, juce::String& error)
{
    if (! ensureRuntime (error)) return nullptr;
    auto m = std::make_shared<OrtVoiceModel>();
    if (! m->sess.open (onnx, error)) return nullptr;
    return m;
}
} // namespace kmort

#else
namespace kmort
{
juce::String backendInfo() { return "-"; }
void setPreferGpu (bool) {}
void setCpuPower (int) {}
int cpuPower() { return 1; }
bool preferGpu() { return false; }
bool gpuAvailable() { return false; }
bool ensureRuntime (juce::String& error) { error = "Dieses Plugin wurde ohne ONNX Runtime gebaut"; return false; }
bool runtimeAvailable() { return false; }
std::shared_ptr<km::ContentModel> loadContent (const juce::File&, juce::String& e) { ensureRuntime (e); return nullptr; }
std::shared_ptr<km::VoiceModel> loadVoice (const juce::File&, juce::String& e) { ensureRuntime (e); return nullptr; }
}
#endif

//==============================================================================
namespace kmort
{
namespace
{
    std::mutex cacheMx;
    std::map<juce::String, std::weak_ptr<km::ContentModel>> contentCache;
    std::map<juce::String, std::weak_ptr<km::VoiceModel>> voiceCache;
    juce::String cacheKey (const juce::File& f) { return f.getFullPathName() + (preferGpu() ? "|G" : "|C") + juce::String (cpuPower()); }
}

std::shared_ptr<km::ContentModel> cachedContent (const juce::File& onnx, juce::String& error)
{
    std::lock_guard<std::mutex> lk (cacheMx);
    auto& w = contentCache[cacheKey (onnx)];
    if (auto m = w.lock()) return m;
    auto m = loadContent (onnx, error);
    w = m;
    return m;
}

std::shared_ptr<km::VoiceModel> cachedVoice (const juce::File& onnx, juce::String& error)
{
    std::lock_guard<std::mutex> lk (cacheMx);
    auto& w = voiceCache[cacheKey (onnx)];
    if (auto m = w.lock()) return m;
    auto m = loadVoice (onnx, error);
    w = m;
    return m;
}
}
