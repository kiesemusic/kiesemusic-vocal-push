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

#if KM_HAS_ORT
 #include <onnxruntime_c_api.h>

namespace kmort
{
namespace
{
    const OrtApi* api = nullptr;
    OrtEnv* env = nullptr;
    juce::DynamicLibrary* lib = nullptr;
    std::mutex initMx;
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
        c.add (dir.getChildFile ("kmonnxruntime.dll"));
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
            if (s) api->ReleaseSession (s);
            if (mem) api->ReleaseMemoryInfo (mem);
        }
        bool open (const juce::File& f, juce::String& err)
        {
            OrtSessionOptions* so = nullptr;
            if (auto e = takeError (api->CreateSessionOptions (&so)); e.isNotEmpty()) { err = e; return false; }
            const int threads = juce::jlimit (1, 4, juce::SystemStats::getNumCpus() / 2);
            api->SetIntraOpNumThreads (so, threads);
            api->SetInterOpNumThreads (so, 1);
            api->SetSessionGraphOptimizationLevel (so, ORT_ENABLE_ALL);
           #if JUCE_WINDOWS
            const juce::String path = f.getFullPathName();
            auto st = api->CreateSession (env, path.toWideCharPointer(), so, &s);
           #else
            auto st = api->CreateSession (env, f.getFullPathName().toRawUTF8(), so, &s);
           #endif
            api->ReleaseSessionOptions (so);
            if (auto e = takeError (st); e.isNotEmpty()) { err = e; s = nullptr; return false; }
            if (auto e = takeError (api->CreateCpuMemoryInfo (OrtArenaAllocator, OrtMemTypeDefault, &mem)); e.isNotEmpty()) { err = e; return false; }
            return true;
        }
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

    struct OrtContentModel : km::ContentModel
    {
        Session sess;
        std::vector<int64_t> dims;
        bool run (const float* wav16k, int n, std::vector<float>& feats, int& t) override
        {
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
        std::vector<int64_t> dims;
        bool run (const float* phone, int T, const int64_t* pitch, const float* nsff0, const float* rnd, std::vector<float>& audio) override
        {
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
    for (auto& f : candidates())
    {
        if (! f.existsAsFile()) continue;
        auto* l = new juce::DynamicLibrary();
        if (! l->open (f.getFullPathName()))
        {
           #if JUCE_WINDOWS
            initError = "kmonnxruntime.dll laesst sich nicht laden (Fehler " + juce::String ((int) GetLastError()) + ") - evtl. fehlt das Microsoft Visual C++ Redistributable";
           #else
            initError = "libkmonnxruntime laesst sich nicht laden";
           #endif
            delete l; continue;
        }
        using GetBase = const OrtApiBase* (ORT_API_CALL*) (void);
        auto fn = (GetBase) l->getFunction ("OrtGetApiBase");
        if (fn == nullptr) { delete l; continue; }
        const OrtApiBase* base = fn();
        api = base != nullptr ? base->GetApi (ORT_API_VERSION) : nullptr;
        if (api == nullptr) { initError = "ONNX Runtime zu alt"; delete l; continue; }
        if (auto e = takeError (api->CreateEnv (ORT_LOGGING_LEVEL_ERROR, "kmvocalpush", &env)); e.isNotEmpty()) { initError = e; api = nullptr; delete l; continue; }
        lib = l;
        return true;
    }
    if (initError.isEmpty())
    {
        juce::StringArray tried;
        for (auto& f : candidates()) tried.add (f.getFullPathName() + (f.existsAsFile() ? " (vorhanden, laesst sich nicht laden)" : " (fehlt)"));
        initError = "KI-Laufzeit (kmonnxruntime) nicht geladen. Gesucht: " + tried.joinIntoString (" | ");
    }
    error = initError;
    return false;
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
bool ensureRuntime (juce::String& error) { error = "Dieses Plugin wurde ohne ONNX Runtime gebaut"; return false; }
bool runtimeAvailable() { return false; }
std::shared_ptr<km::ContentModel> loadContent (const juce::File&, juce::String& e) { ensureRuntime (e); return nullptr; }
std::shared_ptr<km::VoiceModel> loadVoice (const juce::File&, juce::String& e) { ensureRuntime (e); return nullptr; }
}
#endif
