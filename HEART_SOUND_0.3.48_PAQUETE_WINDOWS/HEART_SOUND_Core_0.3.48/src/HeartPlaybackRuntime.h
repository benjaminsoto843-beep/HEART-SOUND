#pragma once

#include "HeartPlaybackSession.h"
#include "HeartWasapiOutput.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace heart {
// Owns the lifetime of the WASAPI callback and decoder worker for one session.
// start() requires an already-open Playing session. stop() stops/joins WASAPI
// first, then joins the decoder worker; only after stop() may the caller
// replace/seek/stop the PlaybackSession or change its decoder.
class PlaybackRuntime final {
public:
    explicit PlaybackRuntime(PlaybackSession& session) noexcept;
    ~PlaybackRuntime();
    PlaybackRuntime(const PlaybackRuntime&) = delete;
    PlaybackRuntime& operator=(const PlaybackRuntime&) = delete;

    bool start(std::string& error, const std::string& deviceId = {});
    void stop() noexcept;
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] bool decoderFinished() const noexcept;
    [[nodiscard]] std::string decoderError() const;
    [[nodiscard]] std::uint32_t outputBufferFrames() const noexcept;

private:
    void decodeLoop() noexcept;

    PlaybackSession& session_;
    WasapiOutput output_;
    std::thread decoderThread_;
    std::atomic<bool> stopping_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> decoderFinished_{false};
    mutable std::mutex errorMutex_;
    std::string decoderError_;
};
}
