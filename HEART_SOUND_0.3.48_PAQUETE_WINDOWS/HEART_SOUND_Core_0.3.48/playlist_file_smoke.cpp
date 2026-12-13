#include "HeartPlaylistFile.h"
#include "HeartLibrary.h"
#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "heart_sound_m3u8_roundtrip";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "music" / "sub", ec);
    if (ec) return 1;
    for (const auto& name : {"music/First Song.wav", "music/sub/Second Song.wav", "music/ignore.txt"}) {
        std::ofstream f(root / name, std::ios::binary);
        f << "dummy";
    }
    heart::MusicLibrary sourceLibrary;
    const auto scan = sourceLibrary.scanDirectory(root / "music", true);
    if (scan.added != 2 || sourceLibrary.size() != 2) return 2;
    heart::LibraryPlaylist sourcePlaylist;
    if (!sourcePlaylist.loadAll(sourceLibrary) || sourcePlaylist.size() != 2) return 3;
    const auto* second = sourceLibrary.search("Second Song").front();
    if (!sourcePlaylist.selectTrack(sourceLibrary, second->id)) return 4;
    const fs::path m3u = root / "lists" / "Favorites.m3u8";
    fs::create_directories(m3u.parent_path(), ec);
    std::string error;
    if (!heart::PlaylistFile::saveM3U8(m3u, sourceLibrary, sourcePlaylist, error)) {
        std::cerr << error << '\n'; return 5;
    }
    {
        std::ofstream append(m3u, std::ios::binary | std::ios::app);
        append << "../music/First Song.wav\r\n";
        append << "../music/not-here.wav\r\n";
        append << "../music/ignore.txt\r\n";
    }
    heart::MusicLibrary restoredLibrary;
    heart::LibraryPlaylist restoredPlaylist;
    heart::PlaylistFileReport report;
    if (!heart::PlaylistFile::loadM3U8(m3u, restoredLibrary, restoredPlaylist, report, error)) {
        std::cerr << error << '\n'; return 6;
    }
    if (report.loaded != 3 || report.missing != 1 || report.skipped != 1 ||
        restoredPlaylist.size() != 3 || restoredLibrary.size() != 2) return 7;
    const auto* restoredFirst = restoredLibrary.find(restoredPlaylist.queue().idAt(0));
    const auto* restoredSecond = restoredLibrary.find(restoredPlaylist.queue().idAt(1));
    if (!restoredFirst || !restoredSecond) return 8;
    if (restoredFirst->title != "First Song" || restoredSecond->title != "Second Song") return 9;
    if (restoredPlaylist.queue().idAt(0) != restoredPlaylist.queue().idAt(2)) return 13;
    // Loading the same playlist again must not duplicate library tracks or queue entries.
    if (!heart::PlaylistFile::loadM3U8(m3u, restoredLibrary, restoredPlaylist, report, error)) return 10;
    if (restoredLibrary.size() != 2 || restoredPlaylist.size() != 3 || report.loaded != 3) return 11;
    if (heart::PlaylistFile::saveM3U8({}, restoredLibrary, restoredPlaylist, error)) return 12;
    fs::remove_all(root, ec);
    std::cout << "M3U8 playlist round-trip passed\n";
    return 0;
}
