#include "Transcriber.h"
#include <algorithm>
#include <stdexcept>

// The runtime is loaded by full path at run time. Windows ships its own, older
// onnxruntime.dll in System32, and a plugin must not pick that one up.
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

namespace a2m
{
namespace
{
void initRuntime (const std::string& path)
{
    using GetApiBase = const OrtApiBase* (ORT_API_CALL*) ();
#ifdef _WIN32
    const int len = MultiByteToWideChar (CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wide ((size_t) len, L'\0');
    MultiByteToWideChar (CP_UTF8, 0, path.c_str(), -1, wide.data(), len);
    HMODULE lib = LoadLibraryExW (wide.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    auto get = lib ? reinterpret_cast<GetApiBase> (GetProcAddress (lib, "OrtGetApiBase")) : nullptr;
#else
    void* lib = dlopen (path.c_str(), RTLD_NOW | RTLD_LOCAL);
    auto get = lib ? reinterpret_cast<GetApiBase> (dlsym (lib, "OrtGetApiBase")) : nullptr;
#endif
    if (get == nullptr)
        throw std::runtime_error ("No se pudo cargar ONNX Runtime: " + path);

    const OrtApi* api = get()->GetApi (ORT_API_VERSION);
    if (api == nullptr)
        throw std::runtime_error ("Version de ONNX Runtime incompatible");
    Ort::InitApi (api);
}
}

struct Model::Impl
{
    Ort::Env env { ORT_LOGGING_LEVEL_ERROR, "a2m" };
    std::unique_ptr<Ort::Session> session;
};

Model::Model (const std::string& runtimePath, const void* data, size_t size)
{
    initRuntime (runtimePath);
    impl = std::make_unique<Impl>();
    Ort::SessionOptions options;
    options.SetGraphOptimizationLevel (ORT_ENABLE_ALL);
    impl->session = std::make_unique<Ort::Session> (impl->env, data, size, options);
}

Model::~Model() = default;

Activations Model::run (const std::vector<float>& audio, const std::function<bool (float)>& progress)
{
    constexpr int windowSamples = modelSampleRate * 2 - 256;
    constexpr int overlapFrames = 30, overlapSamples = overlapFrames * 256;
    constexpr int hop = windowSamples - overlapSamples;
    constexpr int framesPerWindow = 172, keys = 88;

    Activations result;
    if (audio.empty())
        return result;

    std::vector<float> padded ((size_t) overlapSamples / 2, 0.0f);
    padded.insert (padded.end(), audio.begin(), audio.end());

    auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
    const int64_t shape[] = { 1, windowSamples, 1 };
    const char* inputs[] = { "serving_default_input_2:0" };
    const char* outputs[] = { "StatefulPartitionedCall:1", "StatefulPartitionedCall:2" }; // note, onset

    std::vector<float> window ((size_t) windowSamples);

    for (size_t pos = 0; pos < padded.size(); pos += hop)
    {
        if (progress && ! progress ((float) pos / (float) padded.size()))
            return {};

        std::fill (window.begin(), window.end(), 0.0f);
        const auto count = std::min ((size_t) windowSamples, padded.size() - pos);
        std::copy_n (padded.begin() + (std::ptrdiff_t) pos, count, window.begin());

        auto input = Ort::Value::CreateTensor<float> (memory, window.data(), window.size(), shape, 3);
        auto values = impl->session->Run (Ort::RunOptions { nullptr }, inputs, &input, 1, outputs, 2);

        Matrix* targets[] = { &result.frames, &result.onsets };
        for (int i = 0; i < 2; ++i)
        {
            const float* d = values[(size_t) i].GetTensorData<float>();
            targets[i]->data.insert (targets[i]->data.end(),
                                     d + (overlapFrames / 2) * keys,
                                     d + (framesPerWindow - overlapFrames / 2) * keys);
        }
    }

    const auto wanted = (size_t) ((double) audio.size() / hop * (framesPerWindow - overlapFrames));
    for (Matrix* m : { &result.frames, &result.onsets })
    {
        m->rows = (int) std::min (wanted, m->data.size() / keys);
        m->data.resize ((size_t) m->rows * keys);
    }
    return result;
}
}
