#include "HeartWasapiOutput.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <ksmedia.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propsys.h>
#include <wrl/client.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

using Microsoft::WRL::ComPtr;
namespace heart {
namespace {
std::string wideToUtf8(const wchar_t* value) {
    if (!value) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), needed, nullptr, nullptr);
    result.pop_back();
    return result;
}
}

bool WasapiOutput::enumerateRenderDevices(std::vector<WasapiDeviceInfo>& devices, std::string& error) {
    devices.clear();
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninit = SUCCEEDED(init);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) { error = "No se pudo inicializar COM para enumerar dispositivos."; return false; }
    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    ComPtr<IMMDeviceCollection> collection;
    if (SUCCEEDED(hr)) hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    ComPtr<IMMDevice> defaultDevice;
    std::wstring defaultId;
    if (SUCCEEDED(hr) && SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &defaultDevice))) {
        LPWSTR rawId = nullptr;
        if (SUCCEEDED(defaultDevice->GetId(&rawId)) && rawId) { defaultId = rawId; CoTaskMemFree(rawId); }
    }
    UINT count = 0;
    if (SUCCEEDED(hr)) hr = collection->GetCount(&count);
    for (UINT i = 0; SUCCEEDED(hr) && i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(collection->Item(i, &device))) continue;
        LPWSTR rawId = nullptr;
        if (FAILED(device->GetId(&rawId)) || !rawId) continue;
        WasapiDeviceInfo info;
        info.id = wideToUtf8(rawId);
        info.isDefault = defaultId == rawId;
        CoTaskMemFree(rawId);
        ComPtr<IPropertyStore> properties;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties))) {
            PROPVARIANT name; PropVariantInit(&name);
            if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &name)) && name.vt == VT_LPWSTR)
                info.name = wideToUtf8(name.pwszVal);
            PropVariantClear(&name);
        }
        if (info.name.empty()) info.name = "Dispositivo de audio";
        devices.push_back(std::move(info));
    }
    if (FAILED(hr)) error = "No se pudieron enumerar los dispositivos de salida WASAPI.";
    else error.clear();
    if (uninit) CoUninitialize();
    return SUCCEEDED(hr);
}

struct WasapiOutput::Impl {
    std::thread thread;
    std::atomic<bool> stopping{false};
    std::atomic<bool> active{false};
    std::atomic<std::uint32_t> frames{0};
    std::mutex mutex;
    std::condition_variable cv;
    bool startupDone{false};
    bool startupOk{false};
    std::string startupError;
    HANDLE audioEvent{};

    void run(PlaybackPipeline& pipeline, std::uint32_t /*sourceRate*/, const std::string& requestedDeviceId) noexcept {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool uninit = SUCCEEDED(hr);
        auto fail = [&](const char* message) {
            std::lock_guard lock(mutex);
            startupError = message;
            startupDone = true;
            startupOk = false;
            cv.notify_all();
        };
        if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) { fail("No se pudo inicializar COM para WASAPI."); return; }

        ComPtr<IMMDeviceEnumerator> enumerator;
        ComPtr<IMMDevice> device;
        ComPtr<IAudioClient> client;
        ComPtr<IAudioRenderClient> render;
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        format.nChannels = 2;
        format.wBitsPerSample = 32;
        format.nBlockAlign = 8;
        format.cbSize = 0;

        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              IID_PPV_ARGS(&enumerator));
        if (SUCCEEDED(hr)) {
            if (requestedDeviceId.empty()) {
                hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device);
            } else {
                const int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                    requestedDeviceId.data(), static_cast<int>(requestedDeviceId.size()), nullptr, 0);
                if (chars <= 0) {
                    hr = E_INVALIDARG;
                } else {
                    std::wstring wideId(static_cast<std::size_t>(chars), L'\0');
                    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                        requestedDeviceId.data(), static_cast<int>(requestedDeviceId.size()),
                        wideId.data(), chars) != chars) {
                        hr = E_INVALIDARG;
                    } else {
                        hr = enumerator->GetDevice(wideId.c_str(), &device);
                    }
                }
            }
        }
        if (SUCCEEDED(hr) && !requestedDeviceId.empty()) {
            DWORD state = 0;
            hr = device->GetState(&state);
            if (SUCCEEDED(hr) && state != DEVICE_STATE_ACTIVE) hr = AUDCLNT_E_DEVICE_INVALIDATED;
        }
        if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                                reinterpret_cast<void**>(client.GetAddressOf()));
        if (SUCCEEDED(hr)) {
            WAVEFORMATEX* mixFormat = nullptr;
            hr = client->GetMixFormat(&mixFormat);
            if (FAILED(hr) || mixFormat == nullptr || mixFormat->nSamplesPerSec < 8000 || mixFormat->nSamplesPerSec > 384000) {
                if (mixFormat) CoTaskMemFree(mixFormat);
                fail("No se pudo obtener una frecuencia de mezcla válida del dispositivo WASAPI.");
                if (uninit) CoUninitialize();
                return;
            }
            // Request stereo Float32 at the device mix rate. Shared-mode Windows
            // performs its own endpoint-format conversion after accepting this stream.
            format.nSamplesPerSec = mixFormat->nSamplesPerSec;
            format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
            CoTaskMemFree(mixFormat);
            hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, &format, nullptr);
            if (hr != S_OK) {
                fail(hr == S_FALSE
                    ? "El dispositivo no admite estéreo Float32 a su frecuencia de mezcla. No se puede abrir WASAPI con seguridad."
                    : "No se pudo consultar el formato WASAPI del dispositivo seleccionado.");
                if (uninit) CoUninitialize();
                return;
            }
            if (!pipeline.prepareOutputRate(format.nSamplesPerSec)) {
                fail("No se pudo preparar el conversor de frecuencia para el dispositivo WASAPI.");
                if (uninit) CoUninitialize();
                return;
            }
        } else {
            fail(requestedDeviceId.empty()
                ? "No se pudo abrir el dispositivo de audio predeterminado para WASAPI."
                : "No se pudo abrir el dispositivo WASAPI seleccionado. Puede estar desconectado o inactivo.");
            if (uninit) CoUninitialize();
            return;
        }
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                0, 0, &format, nullptr);
        if (FAILED(hr)) {
            fail("WASAPI no pudo inicializar el flujo compartido.");
            if (uninit) CoUninitialize();
            return;
        }
        UINT32 bufferSize{};
        hr = client->GetBufferSize(&bufferSize);
        audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (SUCCEEDED(hr) && audioEvent) hr = client->SetEventHandle(audioEvent);
        if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
        if (FAILED(hr) || !audioEvent || bufferSize == 0) {
            fail("No se pudo preparar el buffer de salida WASAPI.");
            if (audioEvent) { CloseHandle(audioEvent); audioEvent = nullptr; }
            if (uninit) CoUninitialize();
            return;
        }
        frames.store(bufferSize, std::memory_order_relaxed);
        hr = client->Start();
        if (FAILED(hr)) {
            fail("WASAPI no pudo iniciar la reproducción.");
            CloseHandle(audioEvent); audioEvent = nullptr;
            if (uninit) CoUninitialize();
            return;
        }
        {
            std::lock_guard lock(mutex);
            startupDone = true;
            startupOk = true;
            startupError.clear();
            active.store(true, std::memory_order_release);
        }
        cv.notify_all();

        while (!stopping.load(std::memory_order_acquire)) {
            const DWORD wait = WaitForSingleObject(audioEvent, 100);
            if (stopping.load(std::memory_order_acquire)) break;
            if (wait != WAIT_OBJECT_0) continue;
            UINT32 padding{};
            if (FAILED(client->GetCurrentPadding(&padding))) break;
            const UINT32 available = bufferSize > padding ? bufferSize - padding : 0;
            if (available == 0) continue;
            BYTE* data{};
            if (FAILED(render->GetBuffer(available, &data))) break;
            pipeline.renderAtOutputRate(reinterpret_cast<float*>(data), available);
            if (FAILED(render->ReleaseBuffer(available, 0))) break;
        }
        client->Stop();
        active.store(false, std::memory_order_release);
        if (audioEvent) { CloseHandle(audioEvent); audioEvent = nullptr; }
        if (uninit) CoUninitialize();
    }
};

WasapiOutput::WasapiOutput() : impl_(std::make_unique<Impl>()) {}
WasapiOutput::~WasapiOutput() { stop(); }
bool WasapiOutput::start(PlaybackPipeline& pipeline, std::uint32_t rate, std::string& error,
                         const std::string& deviceId) {
    stop();
    if (rate < 8000 || rate > 384000) { error = "Frecuencia de muestreo no válida."; return false; }
    auto& p = *impl_;
    p.stopping.store(false, std::memory_order_release);
    { std::lock_guard lock(p.mutex); p.startupDone = false; p.startupOk = false; p.startupError.clear(); }
    try { p.thread = std::thread([&p, &pipeline, rate, deviceId] { p.run(pipeline, rate, deviceId); }); }
    catch (...) { error = "No se pudo crear el hilo WASAPI."; return false; }
    std::unique_lock lock(p.mutex);
    p.cv.wait(lock, [&p] { return p.startupDone; });
    const bool ok = p.startupOk;
    error = p.startupError;
    lock.unlock();
    if (!ok && p.thread.joinable()) p.thread.join();
    return ok;
}
void WasapiOutput::stop() noexcept {
    if (!impl_) return;
    auto& p = *impl_;
    p.stopping.store(true, std::memory_order_release);
    // The event handle is owned and closed by the WASAPI thread. Avoid
    // touching it here: the thread may already be tearing down the client.
    // The bounded 100 ms wait in the worker guarantees prompt shutdown.
    if (p.thread.joinable()) p.thread.join();
    p.active.store(false, std::memory_order_release);
    p.frames.store(0, std::memory_order_relaxed);
}
bool WasapiOutput::running() const noexcept { return impl_ && impl_->active.load(std::memory_order_acquire); }
std::uint32_t WasapiOutput::bufferFrames() const noexcept { return impl_ ? impl_->frames.load(std::memory_order_relaxed) : 0; }
} // namespace heart
#else
namespace heart {
bool WasapiOutput::enumerateRenderDevices(std::vector<WasapiDeviceInfo>& devices, std::string& error) {
    devices.clear(); error = "La enumeración WASAPI solo está disponible en Windows."; return false;
}
struct WasapiOutput::Impl {};
WasapiOutput::WasapiOutput() : impl_(std::make_unique<Impl>()) {}
WasapiOutput::~WasapiOutput() = default;
bool WasapiOutput::start(PlaybackPipeline&, std::uint32_t, std::string& error, const std::string&) { error = "WASAPI solo está disponible en Windows."; return false; }
void WasapiOutput::stop() noexcept {}
bool WasapiOutput::running() const noexcept { return false; }
std::uint32_t WasapiOutput::bufferFrames() const noexcept { return 0; }
}
#endif
