#include "HeartLibrary.h"
#include "HeartPlaylistTransport.h"
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    heart::MusicLibrary library;
    const auto report = library.scanDirectory(std::filesystem::path(argv[1]), false);
    if (report.added < 2 || library.size() < 2) {
        std::cerr << "Se requieren al menos dos archivos de prueba.\n";
        return 3;
    }
    heart::LibraryPlaylist playlist;
    if (!playlist.loadAll(library) || !playlist.select(library, 0)) return 4;
    heart::PlaybackSession session(32768, 1024);
    heart::PlaylistTransport transport(library, playlist, session);
    heart::Settings settings{};
    std::string error;
    if (transport.advanceIfEnded(settings, 48000, error) || error.empty()) return 5;
    if (!transport.startCurrent(settings, 48000, error)) {
        std::cerr << error << '\n';
        return 6;
    }
    float output[2048]{};
    for (int i = 0; i < 10000 && session.state() == heart::PlaybackState::Playing; ++i) {
        session.pump(error);
        if (!error.empty()) { std::cerr << error << '\n'; return 7; }
        session.render(output, 1024);
    }
    if (session.state() != heart::PlaybackState::Ended) {
        std::cerr << "La pista de prueba no llegó al final.\n";
        return 8;
    }
    // No callback/worker is active in this smoke test, so the control-thread
    // transition can safely replace the ended session with the next queue item.
    if (!transport.advanceIfEnded(settings, 48000, error)) {
        std::cerr << error << '\n'; return 9;
    }
    if (session.state() != heart::PlaybackState::Playing) return 10;
    for (int i = 0; i < 10000 && session.state() == heart::PlaybackState::Playing; ++i) {
        session.pump(error);
        if (!error.empty()) return 11;
        session.render(output, 1024);
    }
    if (session.state() != heart::PlaybackState::Ended) return 12;
    // Manual previous/next and direct selection share the same safe transition.
    if (!transport.playPrevious(settings, 48000, error)) {
        std::cerr << error << '\n'; return 13;
    }
    if (session.state() != heart::PlaybackState::Playing) return 14;
    const auto firstId = playlist.queue().idAt(0);
    if (!transport.playTrack(firstId, settings, 48000, error)) {
        std::cerr << error << '\n'; return 15;
    }
    if (session.state() != heart::PlaybackState::Playing) return 16;
    if (!transport.playNext(settings, 48000, error)) {
        std::cerr << error << '\n'; return 17;
    }
    if (session.state() != heart::PlaybackState::Playing) return 18;
    transport.stop();
    std::cout << "Playlist transport smoke test passed\n";
    return 0;
}
