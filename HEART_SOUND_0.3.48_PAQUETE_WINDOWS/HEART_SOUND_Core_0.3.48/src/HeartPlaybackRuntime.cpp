#include "HeartPlaybackRuntime.h"
#include <chrono>

namespace heart {
PlaybackRuntime::PlaybackRuntime(PlaybackSession& session) noexcept : session_(session) {}
PlaybackRuntime::~PlaybackRuntime() { stop(); }

bool PlaybackRuntime::start(std::string& error, const std::string& deviceId) {
    if (running_.load(std::memory_order_acquire) || decoderThread_.joinable()) {
        error = "El motor de salida ya está iniciado.";
        return false;
    }
    if (session_.state() != PlaybackState::Playing) {
        error = "Abre una canción y déjala en reproducción antes de iniciar WASAPI.";
        return false;
    }
    {
        std::lock_guard lock(errorMutex_);
        decoderError_.clear();
    }
    decoderFinished_.store(false, std::memory_order_release);
    stopping_.store(false, std::memory_order_release);

    if (!output_.start(session_.outputPipeline(), session_.outputRateHz(), error, deviceId)) return false;
    try {
        decoderThread_ = std::thread(&PlaybackRuntime::decodeLoop, this);
    } catch (...) {
        output_.stop();
        error = "No se pudo crear el hilo de decodificación.";
        return false;
    }
    running_.store(true, std::memory_order_release);
    error.clear();
    return true;
}

void PlaybackRuntime::decodeLoop() noexcept {
    while (!stopping_.load(std::memory_order_acquire)) {
        const auto state = session_.state();
        if (state == PlaybackState::Ended || state == PlaybackState::Stopped || state == PlaybackState::Error)
            break;
        std::string error;
        const auto decoded = session_.pump(error);
        if (!error.empty()) {
            std::lock_guard lock(errorMutex_);
            decoderError_ = error;
            session_.markError();
            break;
        }
        // A full ring returns zero; sleep briefly rather than spin. Paused
        // sessions also return zero and resume naturally when state changes.
        if (decoded == 0) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    decoderFinished_.store(true, std::memory_order_release);
}

void PlaybackRuntime::stop() noexcept {
    stopping_.store(true, std::memory_order_release);
    // The device callback must be joined before the session/pipeline is reset.
    output_.stop();
    if (decoderThread_.joinable()) decoderThread_.join();
    running_.store(false, std::memory_order_release);
}

bool PlaybackRuntime::running() const noexcept {
    return running_.load(std::memory_order_acquire) && output_.running();
}
bool PlaybackRuntime::decoderFinished() const noexcept {
    return decoderFinished_.load(std::memory_order_acquire);
}
std::string PlaybackRuntime::decoderError() const {
    std::lock_guard lock(errorMutex_);
    return decoderError_;
}
std::uint32_t PlaybackRuntime::outputBufferFrames() const noexcept { return output_.bufferFrames(); }
}
