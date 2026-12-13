#pragma once
#include <filesystem>
#include <string>

namespace heart {
class MusicLibrary;
class LibraryPlaylist;

struct PlaylistFileReport {
    std::size_t loaded{};
    std::size_t missing{};
    std::size_t skipped{};
};

// UTF-8 M3U8 playlist persistence. File I/O is control-thread only.
class PlaylistFile final {
public:
    static bool saveM3U8(const std::filesystem::path& destination,
                         const MusicLibrary& library,
                         const LibraryPlaylist& playlist,
                         std::string& error);
    static bool loadM3U8(const std::filesystem::path& source,
                         MusicLibrary& library,
                         LibraryPlaylist& playlist,
                         PlaylistFileReport& report,
                         std::string& error);
};
}
