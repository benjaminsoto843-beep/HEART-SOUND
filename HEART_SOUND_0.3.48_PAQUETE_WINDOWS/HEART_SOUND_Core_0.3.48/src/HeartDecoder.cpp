#include "HeartDecoder.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace heart {
namespace {
using Count = std::int64_t;
struct SfInfo { Count frames; int samplerate; int channels; int format; int sections; int seekable; };
struct SndApi {
#ifdef _WIN32
    HMODULE lib{};
    void* symbol(const char* n) { return reinterpret_cast<void*>(GetProcAddress(lib, n)); }
#else
    void* lib{};
    void* symbol(const char* n) { return dlsym(lib, n); }
#endif
    using Open = void* (*)(const char*, int, SfInfo*);
    using Close = int (*)(void*);
    using Read = Count (*)(void*, float*, Count);
    using Seek = Count (*)(void*, Count, int);
    using Error = const char* (*)(void*);
    Open open{}; Close close{}; Read read{}; Seek seek{}; Error error{};
    bool load() {
        if (lib) return open && close && read && seek && error;
#ifdef _WIN32
        const char* names[] = {"libsndfile-1.dll", "sndfile.dll"};
        for (auto n : names) if ((lib = LoadLibraryA(n))) break;
#else
        const char* names[] = {"libsndfile.so.1", "libsndfile.so", "libsndfile.dylib"};
        for (auto n : names) if ((lib = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break;
#endif
        if (!lib) return false;
        open = reinterpret_cast<Open>(symbol("sf_open"));
        close = reinterpret_cast<Close>(symbol("sf_close"));
        read = reinterpret_cast<Read>(symbol("sf_readf_float"));
        seek = reinterpret_cast<Seek>(symbol("sf_seek"));
        error = reinterpret_cast<Error>(symbol("sf_strerror"));
        return open && close && read && seek && error;
    }
    ~SndApi() {
#ifdef _WIN32
        if (lib) FreeLibrary(lib);
#else
        if (lib) dlclose(lib);
#endif
    }
};
}
struct AudioDecoder::Impl { SndApi api; void* file{}; SfInfo raw{}; AudioInfo metadata{}; std::vector<float> scratch; };
AudioDecoder::AudioDecoder() : impl_(std::make_unique<Impl>()) {}
AudioDecoder::~AudioDecoder() { close(); }
AudioDecoder::AudioDecoder(AudioDecoder&&) noexcept = default;
AudioDecoder& AudioDecoder::operator=(AudioDecoder&&) noexcept = default;
bool AudioDecoder::open(const std::string& path, std::string& error) {
    close();
    if (!impl_) impl_ = std::make_unique<Impl>();
    if (!impl_->api.load()) { error = "No se encontró libsndfile o faltan sus funciones."; return false; }
    impl_->file = impl_->api.open(path.c_str(), 0x10, &impl_->raw); // SFM_READ
    if (!impl_->file) { const char* e = impl_->api.error(nullptr); error = e ? e : "No se pudo abrir el audio."; return false; }
    if (impl_->raw.frames < 0 || impl_->raw.samplerate < 1 || impl_->raw.channels < 1 || impl_->raw.channels > 32) {
        error = "Metadatos de audio no válidos."; close(); return false;
    }
    impl_->metadata = {impl_->raw.frames, impl_->raw.samplerate, impl_->raw.channels,
        static_cast<double>(impl_->raw.frames) / impl_->raw.samplerate};
    error.clear(); return true;
}
void AudioDecoder::close() noexcept { if (impl_ && impl_->file) { impl_->api.close(impl_->file); impl_->file = nullptr; } if (impl_) impl_->metadata = {}; }
bool AudioDecoder::isOpen() const noexcept { return impl_ && impl_->file; }
AudioInfo AudioDecoder::info() const noexcept { return impl_ ? impl_->metadata : AudioInfo{}; }
std::size_t AudioDecoder::readStereo(float* out, std::size_t maxFrames, std::string& error) {
    if (!isOpen() || (!out && maxFrames)) { error = "Decodificador cerrado o salida nula."; return 0; }
    if (maxFrames == 0) { error.clear(); return 0; }
    // Keep decoding bounded and reuse storage between calls. This method is
    // control/worker-thread only; it must never run in the real-time callback.
    constexpr std::size_t kMaxReadFrames = 1U << 20U;
    if (maxFrames > kMaxReadFrames) { error = "Bloque superior al límite de 1.048.576 frames."; return 0; }
    const auto ch = static_cast<std::size_t>(impl_->raw.channels);
    if (maxFrames > static_cast<std::size_t>(std::numeric_limits<Count>::max()) / ch) { error = "Bloque demasiado grande."; return 0; }
    try { impl_->scratch.resize(maxFrames * ch); }
    catch (const std::bad_alloc&) { error = "Memoria insuficiente para el bloque de decodificación."; return 0; }
    const Count got = impl_->api.read(impl_->file, impl_->scratch.data(), static_cast<Count>(maxFrames));
    if (got < 0) { const char* e = impl_->api.error(impl_->file); error = e ? e : "Error de decodificación."; return 0; }
    const auto frames = static_cast<std::size_t>(got);
    for (std::size_t i = 0; i < frames; ++i) {
        float l = impl_->scratch[i * ch], r = ch > 1 ? impl_->scratch[i * ch + 1] : l;
        if (ch > 2) { float extras = 0.0F; for (std::size_t c = 2; c < ch; ++c) extras += impl_->scratch[i * ch + c];
            const float contribution = extras * (0.25F / static_cast<float>(ch - 2)); l += contribution; r += contribution; }
        out[2 * i] = std::isfinite(l) ? std::clamp(l, -1.0F, 1.0F) : 0.0F;
        out[2 * i + 1] = std::isfinite(r) ? std::clamp(r, -1.0F, 1.0F) : 0.0F;
    }
    error.clear(); return frames;
}
bool AudioDecoder::seek(std::int64_t frame, std::string& error) {
    if (!isOpen()) { error = "Decodificador cerrado."; return false; }
    frame = std::clamp<std::int64_t>(frame, 0, impl_->raw.frames);
    if (impl_->api.seek(impl_->file, frame, 0) < 0) { const char* e = impl_->api.error(impl_->file); error = e ? e : "No se pudo buscar esa posición."; return false; }
    error.clear(); return true;
}
}
