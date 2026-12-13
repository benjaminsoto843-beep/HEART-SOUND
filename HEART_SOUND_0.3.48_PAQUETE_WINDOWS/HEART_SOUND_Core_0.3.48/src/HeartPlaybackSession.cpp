#include "HeartPlaybackSession.h"
#include <algorithm>

namespace heart {
PlaybackSession::PlaybackSession(std::size_t ringCapacityFrames, std::size_t decodeBlockFrames)
    : pipeline_(ringCapacityFrames, decodeBlockFrames) {}

bool PlaybackSession::open(const std::string& path, Settings settings,
                           std::uint32_t outputRateHz, std::string& error) {
    // The caller must have stopped/joined prior callback and worker activity.
    if (state() != PlaybackState::Stopped) stop();
    decoder_.close();
    if (!decoder_.open(path, error)) { state_.store(PlaybackState::Error, std::memory_order_release); return false; }
    if (outputRateHz < 8000 || outputRateHz > 384000 || !pipeline_.start(decoder_, settings)) {
        error = "No se pudo iniciar el motor de reproducción con este formato.";
        decoder_.close(); state_.store(PlaybackState::Error, std::memory_order_release); return false;
    }
    if (!pipeline_.prepareOutputRate(outputRateHz)) {
        error = "No se pudo configurar la frecuencia de salida.";
        pipeline_.stop(); decoder_.close(); state_.store(PlaybackState::Error, std::memory_order_release); return false;
    }
    settings_ = settings;
    outputRateHz_ = outputRateHz;
    seekBaseSeconds_ = 0.0;
    error.clear();
    state_.store(PlaybackState::Playing, std::memory_order_release);
    return true;
}

bool PlaybackSession::pause() noexcept {
    PlaybackState expected = PlaybackState::Playing;
    if (!state_.compare_exchange_strong(expected, PlaybackState::Paused,
                                        std::memory_order_acq_rel)) return false;
    pipeline_.setPlaybackEnabled(false);
    return true;
}
bool PlaybackSession::resume() noexcept {
    PlaybackState expected = PlaybackState::Paused;
    if (!state_.compare_exchange_strong(expected, PlaybackState::Playing,
                                        std::memory_order_acq_rel)) return false;
    pipeline_.setPlaybackEnabled(true);
    return true;
}

bool PlaybackSession::seek(std::int64_t frame, std::string& error) {
    if (state() != PlaybackState::Paused || !decoder_.isOpen()) {
        error = "Pausa la reproducción antes de buscar una posición."; return false;
    }
    // Caller must quiesce/join both worker and audio callback before this operation.
    pipeline_.stop();
    if (!decoder_.seek(frame, error)) {
        state_.store(PlaybackState::Error, std::memory_order_release); return false;
    }
    if (!pipeline_.start(decoder_, settings_) || !pipeline_.prepareOutputRate(outputRateHz_)) {
        error = "No se pudo reanudar el motor después de la búsqueda.";
        state_.store(PlaybackState::Error, std::memory_order_release); return false;
    }
    seekBaseSeconds_ = static_cast<double>(frame) / static_cast<double>(decoder_.info().sampleRate);
    error.clear();
    return true; // remains paused until resume()
}

double PlaybackSession::positionSeconds() const noexcept {
    const auto rendered = pipeline_.renderedOutputFrames();
    const double elapsed = outputRateHz_ == 0U ? 0.0 :
        static_cast<double>(rendered) / static_cast<double>(outputRateHz_);
    const double duration = decoder_.info().durationSeconds;
    return duration > 0.0 ? std::clamp(seekBaseSeconds_ + elapsed, 0.0, duration)
                          : seekBaseSeconds_ + elapsed;
}

void PlaybackSession::stop() noexcept {
    // Caller must quiesce/join callback and worker first.
    state_.store(PlaybackState::Stopped, std::memory_order_release);
    seekBaseSeconds_ = 0.0;
    if (pipeline_.running()) pipeline_.stop();
    decoder_.close();
}

std::size_t PlaybackSession::pump(std::string& error) {
    if (state() != PlaybackState::Playing) { error.clear(); return 0; }
    const auto frames = pipeline_.pumpDecoder(error);
    if (pipeline_.endOfStream() && pipeline_.bufferedFrames() == 0)
        state_.store(PlaybackState::Ended, std::memory_order_release);
    return frames;
}

void PlaybackSession::render(float* output, std::size_t frames) noexcept {
    if (output == nullptr || frames == 0) return;
    if (state() == PlaybackState::Playing)
        pipeline_.renderAtOutputRate(output, frames);
    else
        std::fill_n(output, frames * 2U, 0.0F);
}
}
