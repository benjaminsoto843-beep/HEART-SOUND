#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include "HeartPlayer.h"

namespace heart {
enum class AudioFormat : std::uint8_t { Unknown, Wav, Mp3, Flac, Aac, M4a, Ogg, Opus };
struct LibraryTrack {
    std::uint32_t id{};
    std::filesystem::path path;
    std::string title;
    std::string extension;
    std::uintmax_t fileSize{};
    AudioFormat format{AudioFormat::Unknown};
    bool decoderAvailable{};
};
struct ScanReport {
    std::size_t added{};
    std::size_t skipped{};
    std::size_t errors{};
};
// Filesystem/library operations belong on a control thread, never the audio callback.
class MusicLibrary final {
public:
    ScanReport scanDirectory(const std::filesystem::path& root, bool recursive = true);
    // Adds one supported audio file; returns false for duplicates or unsupported files.
    bool addFile(const std::filesystem::path& file, ScanReport* report = nullptr);
    void clear() noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return tracks_.size(); }
    [[nodiscard]] const LibraryTrack* at(std::size_t index) const noexcept;
    [[nodiscard]] const LibraryTrack* find(std::uint32_t id) const noexcept;
    [[nodiscard]] std::vector<const LibraryTrack*> search(std::string_view query) const;
    // Removes entries whose files no longer exist or are no longer regular files.
    std::size_t removeMissingFiles();
    [[nodiscard]] const std::vector<LibraryTrack>& tracks() const noexcept { return tracks_; }
private:
    std::vector<LibraryTrack> tracks_;
    std::uint32_t nextId_{1};
    static AudioFormat detectFormat(const std::string& extension) noexcept;
    bool containsPath(const std::filesystem::path& path) const;
};
// Connects the scanned library to the fixed-capacity transport queue.
// All methods run on the control thread; never call from the audio callback.
class LibraryPlaylist final {
public:
    bool loadAll(const MusicLibrary& library);
    bool loadSearch(const MusicLibrary& library, std::string_view query);
    bool loadTrackIds(const std::uint32_t* ids, std::size_t count) noexcept { return queue_.load(ids, count); }
    bool select(const MusicLibrary& library, std::size_t index) noexcept;
    bool selectTrack(const MusicLibrary& library, std::uint32_t trackId) noexcept;
    bool appendTrack(const MusicLibrary& library, std::uint32_t trackId) noexcept;
    bool removeAt(std::size_t index) noexcept;
    [[nodiscard]] const LibraryTrack* currentTrack(const MusicLibrary& library) const noexcept;
    const LibraryTrack* nextTrack(const MusicLibrary& library) noexcept;
    const LibraryTrack* previousTrack(const MusicLibrary& library) noexcept;
    void setRepeat(RepeatMode mode) noexcept { queue_.setRepeat(mode); }
    bool setShuffle(bool enabled, std::uint32_t seed = 0x9E3779B9U) noexcept {
        return queue_.setShuffle(enabled, seed);
    }
    [[nodiscard]] std::size_t size() const noexcept { return queue_.size(); }
    [[nodiscard]] std::size_t currentIndex() const noexcept { return queue_.currentIndex(); }
    [[nodiscard]] const PlayerQueue& queue() const noexcept { return queue_; }
private:
    PlayerQueue queue_;
    const LibraryTrack* resolve(const MusicLibrary& library, bool forward) noexcept;
};

}
