#pragma once

#include "HeartPlaybackRuntime.h"
#include "HeartPlaylistTransport.h"
#include <memory>
#include <string>

namespace heart {
struct PlaybackStatus {
    PlaybackState state{PlaybackState::Stopped};
    std::string trackTitle;
    std::string trackPath;
    std::string outputDeviceId;
    std::uint32_t outputRateHz{0};
    std::uint32_t outputBufferFrames{0};
    bool outputRunning{false};
    bool decoderFinished{false};
    bool hasTrack{false};
    bool canPause{false};
    bool canResume{false};
    double outputBufferMilliseconds{0.0};
    double positionSeconds{0.0};
    double durationSeconds{0.0};
    double progressRatio{0.0};
    std::string stateLabel;
    std::string outputRateLabel;
    std::string errorMessage;
};

// Owns the safe hand-off between playlist transport and the live audio runtime.
// All public methods are called from the application's control/UI thread.
class PlaylistPlaybackController final {
public:
    PlaylistPlaybackController(const MusicLibrary& library, LibraryPlaylist& playlist,
                               PlaybackSession& session) noexcept;
    ~PlaylistPlaybackController();
    PlaylistPlaybackController(const PlaylistPlaybackController&) = delete;
    PlaylistPlaybackController& operator=(const PlaylistPlaybackController&) = delete;

    bool start(Settings settings, std::uint32_t outputRateHz, std::string& error,
               const std::string& deviceId = {});
    bool pause() noexcept;
    bool resume() noexcept;
    bool next(Settings settings, std::uint32_t outputRateHz, std::string& error);
    bool previous(Settings settings, std::uint32_t outputRateHz, std::string& error);
    // Seeking is accepted only while paused; runtime threads are safely joined first.
    bool seekToSeconds(double seconds, std::string& error);
    bool playTrack(std::uint32_t trackId, Settings settings,
                   std::uint32_t outputRateHz, std::string& error);
    // Call periodically from the UI/control loop. Advances only after EOS.
    // Returns true when a next track was successfully started.
    bool update(Settings settings, std::uint32_t outputRateHz, std::string& error);
    void stop() noexcept;
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] bool decoderFinished() const noexcept;
    [[nodiscard]] std::uint32_t outputBufferFrames() const noexcept;
    [[nodiscard]] std::string decoderError() const;
    // Snapshot for the UI/control thread; never call from the real-time audio callback.
    [[nodiscard]] PlaybackStatus status() const;

private:
    const MusicLibrary& library_;
    LibraryPlaylist& playlist_;
    PlaybackSession& session_;
    PlaylistTransport transport_;
    std::unique_ptr<PlaybackRuntime> runtime_;

    bool startRuntime(std::string& error);
    std::string outputDeviceId_;
    bool replaceTrack(bool (PlaylistTransport::*operation)(Settings, std::uint32_t, std::string&),
                      Settings settings, std::uint32_t outputRateHz, std::string& error);
};
}
