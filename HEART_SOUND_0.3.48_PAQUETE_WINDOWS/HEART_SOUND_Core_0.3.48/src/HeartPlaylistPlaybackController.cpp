#include "HeartPlaylistPlaybackController.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace heart {
PlaylistPlaybackController::PlaylistPlaybackController(const MusicLibrary& library,
        LibraryPlaylist& playlist, PlaybackSession& session) noexcept
    : library_(library), playlist_(playlist), session_(session), transport_(library, playlist, session) {}

PlaylistPlaybackController::~PlaylistPlaybackController() { stop(); }

bool PlaylistPlaybackController::startRuntime(std::string& error) {
    runtime_ = std::make_unique<PlaybackRuntime>(session_);
    if (runtime_->start(error, outputDeviceId_)) return true;
    runtime_.reset();
    transport_.stop();
    return false;
}

bool PlaylistPlaybackController::start(Settings settings, std::uint32_t outputRateHz,
                                       std::string& error, const std::string& deviceId) {
    if (runtime_ || session_.state() != PlaybackState::Stopped) {
        error = "El reproductor ya tiene una sesión activa.";
        return false;
    }
    outputDeviceId_ = deviceId;
    if (!transport_.startCurrent(settings, outputRateHz, error)) {
        outputDeviceId_.clear();
        return false;
    }
    return startRuntime(error);
}

bool PlaylistPlaybackController::pause() noexcept {
    return runtime_ && session_.pause();
}
bool PlaylistPlaybackController::resume() noexcept {
    return runtime_ && session_.resume();
}

bool PlaylistPlaybackController::replaceTrack(
        bool (PlaylistTransport::*operation)(Settings, std::uint32_t, std::string&),
        Settings settings, std::uint32_t outputRateHz, std::string& error) {
    if (!runtime_) {
        error = "El reproductor no está iniciado.";
        return false;
    }
    runtime_->stop();
    runtime_.reset();
    if (!(transport_.*operation)(settings, outputRateHz, error)) {
        // A rejected navigation request leaves the current session untouched;
        // restore its runtime so playback does not silently stop.
        if (session_.state() == PlaybackState::Playing || session_.state() == PlaybackState::Paused) {
            const std::string navigationError = error;
            std::string restartError;
            if (!startRuntime(restartError)) error = navigationError + " " + restartError;
        }
        return false;
    }
    return startRuntime(error);
}

bool PlaylistPlaybackController::next(Settings settings, std::uint32_t outputRateHz,
                                      std::string& error) {
    return replaceTrack(&PlaylistTransport::playNext, settings, outputRateHz, error);
}
bool PlaylistPlaybackController::previous(Settings settings, std::uint32_t outputRateHz,
                                           std::string& error) {
    return replaceTrack(&PlaylistTransport::playPrevious, settings, outputRateHz, error);
}
bool PlaylistPlaybackController::playTrack(std::uint32_t trackId, Settings settings,
        std::uint32_t outputRateHz, std::string& error) {
    if (!runtime_) { error = "El reproductor no está iniciado."; return false; }
    runtime_->stop();
    runtime_.reset();
    if (!transport_.playTrack(trackId, settings, outputRateHz, error)) {
        if (session_.state() == PlaybackState::Playing || session_.state() == PlaybackState::Paused) {
            const std::string navigationError = error;
            std::string restartError;
            if (!startRuntime(restartError)) error = navigationError + " " + restartError;
        }
        return false;
    }
    return startRuntime(error);
}


bool PlaylistPlaybackController::seekToSeconds(double seconds, std::string& error) {
    if (!runtime_ || session_.state() != PlaybackState::Paused) {
        error = "Pausa la canción antes de mover la posición.";
        return false;
    }
    const auto metadata = session_.info();
    if (metadata.sampleRate < 1 || metadata.frames < 0 || !std::isfinite(seconds)) {
        error = "No se pudo determinar la duración de esta canción.";
        return false;
    }
    seconds = std::clamp(seconds, 0.0, metadata.durationSeconds);
    const auto targetFrame = static_cast<std::int64_t>(seconds * static_cast<double>(metadata.sampleRate));
    runtime_->stop();
    runtime_.reset();
    if (!session_.seek(targetFrame, error)) {
        transport_.stop();
        return false;
    }
    if (!session_.resume()) {
        error = "No se pudo preparar la reproducción después de buscar.";
        transport_.stop();
        return false;
    }
    if (!startRuntime(error)) return false;
    if (!session_.pause()) {
        error = "La posición cambió, pero no se pudo mantener la pausa.";
        stop();
        return false;
    }
    error.clear();
    return true;
}

bool PlaylistPlaybackController::update(Settings settings, std::uint32_t outputRateHz,
                                        std::string& error) {
    if (!runtime_) return false;

    // If the device worker exits unexpectedly while the session still claims
    // to be playing, promote that silent-output condition to a session error.
    // Normal EOS and decoder completion are handled by the branches below.
    if (session_.state() == PlaybackState::Playing &&
        !runtime_->running() && !runtime_->decoderFinished()) {
        session_.markError();
        error = "La salida de audio se detuvo inesperadamente. Comprueba el dispositivo de sonido y vuelve a iniciar la canción.";
    }

    // A decoder failure must also retire the live device stream. Otherwise
    // WASAPI can remain active indefinitely while the session renders silence.
    if (session_.state() == PlaybackState::Error) {
        const std::string failure = runtime_->decoderError();
        runtime_->stop();
        runtime_.reset();
        transport_.stop();
        error = failure.empty() ? "La sesión de reproducción terminó por un error." : failure;
        return false;
    }

    if (session_.state() != PlaybackState::Ended) return false;
    runtime_->stop();
    runtime_.reset();
    if (!transport_.advanceIfEnded(settings, outputRateHz, error)) return false;
    return startRuntime(error);
}

void PlaylistPlaybackController::stop() noexcept {
    if (runtime_) {
        runtime_->stop();
        runtime_.reset();
    }
    transport_.stop();
    outputDeviceId_.clear();
}
bool PlaylistPlaybackController::running() const noexcept {
    return runtime_ && runtime_->running();
}
bool PlaylistPlaybackController::decoderFinished() const noexcept {
    return runtime_ && runtime_->decoderFinished();
}
std::uint32_t PlaylistPlaybackController::outputBufferFrames() const noexcept {
    return runtime_ ? runtime_->outputBufferFrames() : 0U;
}
std::string PlaylistPlaybackController::decoderError() const {
    return runtime_ ? runtime_->decoderError() : std::string{};
}

PlaybackStatus PlaylistPlaybackController::status() const {
    PlaybackStatus snapshot;
    snapshot.state = session_.state();
    switch (snapshot.state) {
        case PlaybackState::Stopped: snapshot.stateLabel = "Detenido"; break;
        case PlaybackState::Playing: snapshot.stateLabel = "Reproduciendo"; break;
        case PlaybackState::Paused: snapshot.stateLabel = "En pausa"; break;
        case PlaybackState::Ended: snapshot.stateLabel = "Finalizado"; break;
        case PlaybackState::Error: snapshot.stateLabel = "Error"; break;
    }
    snapshot.canPause = snapshot.state == PlaybackState::Playing;
    snapshot.canResume = snapshot.state == PlaybackState::Paused;
    snapshot.outputDeviceId = outputDeviceId_;
    snapshot.outputRateHz = session_.outputRateHz();
    if (snapshot.outputRateHz != 0U) {
        std::ostringstream rate;
        rate << std::fixed << std::setprecision(snapshot.outputRateHz % 1000U == 0U ? 0 : 1)
             << static_cast<double>(snapshot.outputRateHz) / 1000.0 << " kHz";
        snapshot.outputRateLabel = rate.str();
    }
    if (const auto* track = playlist_.currentTrack(library_)) {
        snapshot.trackTitle = track->title;
        snapshot.trackPath = track->path.string();
        snapshot.hasTrack = true;
    }
    snapshot.positionSeconds = session_.positionSeconds();
    snapshot.durationSeconds = session_.durationSeconds();
    snapshot.progressRatio = snapshot.durationSeconds > 0.0 ?
        std::clamp(snapshot.positionSeconds / snapshot.durationSeconds, 0.0, 1.0) : 0.0;
    if (runtime_) {
        snapshot.outputRunning = runtime_->running();
        snapshot.decoderFinished = runtime_->decoderFinished();
        snapshot.outputBufferFrames = runtime_->outputBufferFrames();
        if (snapshot.outputRateHz != 0U) {
            snapshot.outputBufferMilliseconds =
                1000.0 * static_cast<double>(snapshot.outputBufferFrames) /
                static_cast<double>(snapshot.outputRateHz);
        }
        if (snapshot.state == PlaybackState::Error) snapshot.errorMessage = runtime_->decoderError();
    } else if (snapshot.state == PlaybackState::Error) {
        snapshot.errorMessage = decoderError();
    }
    return snapshot;
}
}
