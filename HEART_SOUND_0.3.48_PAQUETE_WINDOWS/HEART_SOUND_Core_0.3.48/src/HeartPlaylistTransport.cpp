#include "HeartPlaylistTransport.h"

namespace heart {
PlaylistTransport::PlaylistTransport(const MusicLibrary& library,
                                     LibraryPlaylist& playlist,
                                     PlaybackSession& session) noexcept
    : library_(library), playlist_(playlist), session_(session) {}

bool PlaylistTransport::startCurrent(Settings settings, std::uint32_t outputRateHz,
                                     std::string& error) {
    if (session_.state() != PlaybackState::Stopped) {
        error = "Detén y libera la sesión de audio antes de abrir otra pista.";
        return false;
    }
    return openCurrent(settings, outputRateHz, error);
}

bool PlaylistTransport::openCurrent(Settings settings, std::uint32_t outputRateHz,
                                    std::string& error) {
    const auto* track = playlist_.currentTrack(library_);
    if (track == nullptr) {
        error = "No hay una canción seleccionada en la lista.";
        return false;
    }
    return session_.open(track->path.string(), settings, outputRateHz, error);
}

bool PlaylistTransport::advanceIfEnded(Settings settings, std::uint32_t outputRateHz,
                                       std::string& error) {
    if (session_.state() != PlaybackState::Ended) {
        error = "La canción actual todavía no ha terminado.";
        return false;
    }
    // The host must already have quiesced callback and decoder worker.
    const auto* next = playlist_.nextTrack(library_);
    if (next == nullptr) {
        session_.stop();
        error = "No hay otra canción en la lista.";
        return false;
    }
    session_.stop();
    return session_.open(next->path.string(), settings, outputRateHz, error);
}

bool PlaylistTransport::playNext(Settings settings, std::uint32_t outputRateHz,
                                 std::string& error) {
    if (playlist_.nextTrack(library_) == nullptr) {
        error = "No hay una canción siguiente en la lista.";
        return false;
    }
    session_.stop();
    return openCurrent(settings, outputRateHz, error);
}

bool PlaylistTransport::playPrevious(Settings settings, std::uint32_t outputRateHz,
                                      std::string& error) {
    if (playlist_.previousTrack(library_) == nullptr) {
        error = "No hay una canción anterior en la lista.";
        return false;
    }
    session_.stop();
    return openCurrent(settings, outputRateHz, error);
}

bool PlaylistTransport::playTrack(std::uint32_t trackId, Settings settings,
                                  std::uint32_t outputRateHz, std::string& error) {
    if (!playlist_.selectTrack(library_, trackId)) {
        error = "La canción solicitada no pertenece a la lista actual.";
        return false;
    }
    session_.stop();
    return openCurrent(settings, outputRateHz, error);
}

void PlaylistTransport::stop() noexcept {
    // The same callback/worker quiescence contract applies here.
    session_.stop();
}
}
