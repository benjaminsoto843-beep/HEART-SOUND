#include "HeartLibrary.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

int main() {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "heart_sound_library_playlist_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    if (ec) return 1;
    for (const char* name : {"Alpha.mp3", "Beta.flac", "Gamma.wav", "ignore.txt"}) {
        std::ofstream file(root / name, std::ios::binary);
        file << "test";
    }

    heart::MusicLibrary library;
    const auto report = library.scanDirectory(root, false);
    if (report.added != 3 || library.size() != 3) return 2;

    heart::LibraryPlaylist playlist;
    if (!playlist.loadAll(library) || playlist.size() != 3) return 3;
    const auto* first = playlist.nextTrack(library);
    if (!first || first->title != "Alpha") return 4;
    const auto* second = playlist.nextTrack(library);
    if (!second || second->title != "Beta") return 5;
    if (!playlist.previousTrack(library) || playlist.currentTrack(library)->title != "Alpha") return 6;
    if (!playlist.loadSearch(library, "Gamma") || playlist.size() != 1) return 7;
    const auto* gamma = playlist.nextTrack(library);
    if (!gamma || gamma->title != "Gamma") return 8;
    if (playlist.nextTrack(library) != nullptr) return 9;
    playlist.setRepeat(heart::RepeatMode::All);
    if (!playlist.nextTrack(library) || playlist.currentTrack(library)->title != "Gamma") return 10;

    if (!playlist.loadAll(library)) return 11;
    const auto* beta = library.at(1);
    if (!beta || !playlist.selectTrack(library, beta->id)) return 12;
    if (playlist.currentTrack(library)->title != "Beta") return 13;
    const auto* alpha = library.at(0);
    if (!alpha || !playlist.appendTrack(library, alpha->id) || playlist.size() != 4) return 14;
    if (!playlist.removeAt(3) || playlist.size() != 3) return 15;
    if (playlist.removeAt(99)) return 16;
    if (!playlist.selectTrack(library, beta->id) || playlist.currentTrack(library)->title != "Beta") return 17;

    // Repeat and shuffle are transport features, not just queue internals.
    playlist.setRepeat(heart::RepeatMode::Off);
    if (!playlist.setShuffle(true, 12345U)) return 18;
    const auto* shuffledCurrent = playlist.currentTrack(library);
    if (!shuffledCurrent) return 19;
    const auto currentTitle = shuffledCurrent->title;
    if (!playlist.setShuffle(false)) return 20;
    if (!playlist.currentTrack(library) || playlist.currentTrack(library)->title != currentTitle) return 21;
    playlist.setRepeat(heart::RepeatMode::One);
    const auto* repeatOneFirst = playlist.nextTrack(library);
    const auto* repeatOneAgain = playlist.nextTrack(library);
    if (!repeatOneFirst || !repeatOneAgain || repeatOneFirst->id != repeatOneAgain->id) return 22;

    fs::remove_all(root, ec);
    std::cout << "Library playlist integration passed\n";
    return 0;
}
