#pragma once
#include "HeartPlaybackPipeline.h"
#include <atomic>
#include <cstdint>
#include <string>

namespace heart {
enum class PlaybackState : std::uint8_t { Stopped, Playing, Paused, Ended, Error };

// Control-thread owner for one decoded track and its playback pipeline.
// open/seek/stop require the caller to quiesce the audio callback and decoder
// worker first. pump() is the single decoder-worker entry; render() is the
// single audio-callback entry. pause/resume are safe state changes for either.
class PlaybackSession final {
public:
    PlaybackSession(std::size_t ringCapacityFrames = 16384,
                    std::size_t decodeBlockFrames = 2048);
    PlaybackSession(const PlaybackSession&) = delete;
    PlaybackSession& operator=(const PlaybackSession&) = delete;

    bool open(const std::string& path, Settings settings, std::uint32_t outputRateHz,
              std::string& error);
    bool pause() noexcept;
    bool resume() noexcept;
    bool seek(std::int64_t frame, std::string& error);
    void stop() noexcept;
    // Marks an asynchronous decoder/device failure without touching pipeline resources.
    void markError() noexcept { state_.store(PlaybackState::Error, std::memory_order_release); }
    [[nodiscard]] std::uint32_t outputRateHz() const noexcept { return outputRateHz_; }
    std::size_t pump(std::string& error);
    void render(float* stereoOutput, std::size_t frames) noexcept;

    [[nodiscard]] PlaybackState state() const noexcept { return state_.load(std::memory_order_acquire); }
    // Stable bridge for the device backend. Keep the session alive and stop/join
    // the device callback before calling open(), seek(), or stop().
    [[nodiscard]] PlaybackPipeline& outputPipeline() noexcept { return pipeline_; }
    [[nodiscard]] const PlaybackPipeline& outputPipeline() const noexcept { return pipeline_; }
    [[nodiscard]] AudioInfo info() const noexcept { return decoder_.info(); }
    [[nodiscard]] bool endOfStream() const noexcept { return pipeline_.endOfStream(); }
    [[nodiscard]] double positionSeconds() const noexcept;
    [[nodiscard]] double durationSeconds() const noexcept { return decoder_.info().durationSeconds; }
    [[nodiscard]] std::uint64_t underrunFrames() const noexcept { return pipeline_.underrunFrames(); }
private:
    AudioDecoder decoder_;
    PlaybackPipeline pipeline_;
    Settings settings_{};
    std::uint32_t outputRateHz_{48000};
    double seekBaseSeconds_{0.0};
    std::atomic<PlaybackState> state_{PlaybackState::Stopped};
};
}
