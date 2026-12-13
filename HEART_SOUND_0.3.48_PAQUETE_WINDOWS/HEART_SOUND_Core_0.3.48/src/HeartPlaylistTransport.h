#pragma once

#include "HeartLibrary.h"
#include "HeartPlaybackSession.h"
#include <cstdint>
#include <string>

namespace heart {
// Control-thread bridge between a library playlist and one playback session.
// IMPORTANT: startCurrent/advanceIfEnded/stop require the host to quiesce the
// audio callback and stop/join the decoder worker before calling them.
class PlaylistTransport final {
public:
    PlaylistTransport(const MusicLibrary& library, LibraryPlaylist& playlist,
                      PlaybackSession& session) noexcept;

    bool startCurrent(Settings settings, std::uint32_t outputRateHz,
                      std::string& error);
    // Call after EOS has been observed and both callback/worker are quiesced.
    // Returns false if playback has not ended or there is no next track.
    bool advanceIfEnded(Settings settings, std::uint32_t outputRateHz,
                        std::string& error);
    // Manual navigation. The host must quiesce callback/worker before calling.
    bool playNext(Settings settings, std::uint32_t outputRateHz, std::string& error);
    bool playPrevious(Settings settings, std::uint32_t outputRateHz, std::string& error);
    bool playTrack(std::uint32_t trackId, Settings settings,
                   std::uint32_t outputRateHz, std::string& error);
    void stop() noexcept;

private:
    const MusicLibrary& library_;
    LibraryPlaylist& playlist_;
    PlaybackSession& session_;
    bool openCurrent(Settings settings, std::uint32_t outputRateHz, std::string& error);
};
}
