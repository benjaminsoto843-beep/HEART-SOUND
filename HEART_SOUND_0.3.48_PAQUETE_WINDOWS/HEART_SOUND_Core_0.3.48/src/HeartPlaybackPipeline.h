#pragma once
#include "HeartAudioBuffer.h"
#include "HeartDecoder.h"
#include "HeartDsp.h"
#include "HeartSampleRateConverter.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace heart {
// Connects a compressed decoder worker -> preallocated SPSC ring -> DSP callback.
// start/stop and pumpDecoder belong to the control/worker side; render belongs
// exclusively to the audio callback. The decoder must outlive the pipeline run.
class PlaybackPipeline final {
public:
    PlaybackPipeline(std::size_t ringCapacityFrames, std::size_t decodeBlockFrames);
    PlaybackPipeline(const PlaybackPipeline&) = delete;
    PlaybackPipeline& operator=(const PlaybackPipeline&) = delete;

    bool start(AudioDecoder& decoder, Settings settings) noexcept;
    void stop() noexcept;
    // Call from one decoder worker. Returns decoded frames placed in the ring.
    std::size_t pumpDecoder(std::string& error);
    // Call from the device callback. Always fills the requested output; missing
    // frames are zeroed and counted as underruns before DSP processing.
    void render(float* interleavedStereo, std::size_t frames) noexcept;
    // Configure once on the control thread before the device callback starts.
    bool prepareOutputRate(std::uint32_t outputRateHz) noexcept;
    // Atomic gate for the device callback: paused output is silent and does not
    // consume queued frames or advance the rate converter. Safe across threads.
    void setPlaybackEnabled(bool enabled) noexcept { playbackEnabled_.store(enabled, std::memory_order_release); }
    // Device callback variant: source-rate DSP followed by streaming rate conversion.
    // Do not call render() and renderAtOutputRate() concurrently: both consume the SPSC ring.
    void renderAtOutputRate(float* interleavedStereo, std::size_t outputFrames) noexcept;

    [[nodiscard]] bool running() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] bool endOfStream() const noexcept { return endOfStream_.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint64_t underrunFrames() const noexcept { return underrunFrames_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::uint64_t renderedOutputFrames() const noexcept { return renderedOutputFrames_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::size_t bufferedFrames() const noexcept { return ring_.readableFrames(); }
    [[nodiscard]] std::uint32_t latencyFrames() const noexcept { return dsp_.latencyFrames(); }
private:
    AudioRingBuffer ring_;
    Engine dsp_;
    std::vector<float> decodeScratch_;
    std::vector<float> resampleInputScratch_;
    SampleRateConverter outputConverter_;
    std::size_t resamplePendingFrames_{};
    std::uint32_t sourceRateHz_{};
    std::uint32_t outputRateHz_{};
    AudioDecoder* decoder_{};
    std::atomic<bool> running_{false};
    std::atomic<bool> playbackEnabled_{true};
    std::atomic<bool> endOfStream_{false};
    std::atomic<std::uint64_t> underrunFrames_{0};
    std::atomic<std::uint64_t> renderedOutputFrames_{0};
};
}
