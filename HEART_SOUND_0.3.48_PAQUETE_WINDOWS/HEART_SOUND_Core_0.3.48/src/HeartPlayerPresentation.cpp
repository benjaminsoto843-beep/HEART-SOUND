#include "HeartPlayerPresentation.h"
#include <iomanip>
#include <sstream>
#include <algorithm>
#include <cctype>

namespace heart {
PlayerPresentationSnapshot PlayerPresentation::fromStatus(const PlaybackStatus& status) {
    PlayerPresentationSnapshot view;
    view.hasTrack = status.hasTrack;
    view.isPlaying = status.state == PlaybackState::Playing;
    view.isPaused = status.state == PlaybackState::Paused;
    view.primaryText = !status.hasTrack ? "Sin reproducción"
        : (!status.trackTitle.empty() ? status.trackTitle : "Pista sin título");
    view.secondaryText = !status.hasTrack ? "Selecciona una canción de tu biblioteca"
        : (!status.trackPath.empty() ? status.trackPath : "Ubicación no disponible");
    view.trackFileNameText.clear();
    if (status.hasTrack && !status.trackPath.empty()) {
        const auto separator = status.trackPath.find_last_of("/\\");
        const auto filenameStart = separator == std::string::npos ? 0 : separator + 1;
        view.trackFileNameText = filenameStart < status.trackPath.size()
            ? status.trackPath.substr(filenameStart) : "Archivo sin nombre";
    }
    view.trackFormatText = "Formato no identificado";
    if (status.hasTrack && !status.trackPath.empty()) {
        const auto dot = status.trackPath.find_last_of('.');
        if (dot != std::string::npos && dot + 1 < status.trackPath.size()) {
            std::string extension = status.trackPath.substr(dot + 1);
            std::transform(extension.begin(), extension.end(), extension.begin(),
                [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
            if (extension == "MP3" || extension == "FLAC" || extension == "WAV" ||
                extension == "OGG" || extension == "OPUS" || extension == "AAC" ||
                extension == "M4A" || extension == "WMA" || extension == "AIFF") {
                view.trackFormatText = "Formato " + extension;
            }
        }
    }
    if (!status.stateLabel.empty()) {
        view.stateText = status.stateLabel;
    } else {
        switch (status.state) {
        case PlaybackState::Stopped: view.stateText = "Detenido"; break;
        case PlaybackState::Playing: view.stateText = "Reproduciendo"; break;
        case PlaybackState::Paused: view.stateText = "En pausa"; break;
        case PlaybackState::Ended: view.stateText = "Finalizado"; break;
        case PlaybackState::Error: view.stateText = "Error"; break;
        }
    }
    if (!status.outputRateLabel.empty()) {
        view.outputText = status.outputRateLabel;
    } else if (status.outputRateHz > 0) {
        std::ostringstream rate;
        if (status.outputRateHz % 1000 == 0) {
            rate << (status.outputRateHz / 1000) << " kHz";
        } else {
            rate << std::fixed << std::setprecision(1)
                 << (static_cast<double>(status.outputRateHz) / 1000.0) << " kHz";
        }
        view.outputText = rate.str();
    } else {
        view.outputText = "Salida no disponible";
    }
    view.hasExplicitOutputDevice = !status.outputDeviceId.empty();
    view.outputDeviceText = view.hasExplicitOutputDevice
        ? "Dispositivo de salida seleccionado" : "Dispositivo de salida predeterminado";
    if (status.outputRunning && status.outputBufferMilliseconds > 0.0) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(1) << status.outputBufferMilliseconds << " ms de búfer";
        view.bufferText = text.str();
    } else {
        view.bufferText = "Búfer inactivo";
    }
    view.errorText = status.errorMessage;
    view.showError = !status.errorMessage.empty();
    view.showBuffer = status.outputRunning && status.outputBufferMilliseconds > 0.0;
    view.pauseButtonText = status.canPause ? "Pausar" : "Pausa no disponible";
    view.resumeButtonText = status.canResume ? "Reanudar" : "Reanudación no disponible";
    view.trackStatusText = status.hasTrack ? "Pista cargada" : "Sin pista cargada";
    view.showPauseButton = status.canPause;
    view.showResumeButton = status.canResume;
    view.showStopButton = status.hasTrack || status.outputRunning || status.state != PlaybackState::Stopped;
    view.stopButtonText = view.showStopButton ? "Detener" : "Detener (inactivo)";
    if (view.showError) {
        view.accessibilityStatusText = "Error de reproducción: " + view.errorText;
    } else if (view.isPlaying) {
        view.accessibilityStatusText = "Reproduciendo: " + view.primaryText;
    } else if (view.isPaused) {
        view.accessibilityStatusText = "En pausa: " + view.primaryText;
    } else if (status.state == PlaybackState::Ended) {
        view.accessibilityStatusText = "Reproducción finalizada";
    } else {
        view.accessibilityStatusText = "Reproductor detenido";
    }
    return view;
}
}
