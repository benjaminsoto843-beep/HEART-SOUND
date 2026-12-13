#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace heart {
// Single-producer/single-consumer stereo Float32 ring buffer.
// Allocate/configure it before playback. push() is for the decoder worker;
// pop() is for the audio callback. Neither operation allocates or blocks.
class AudioRingBuffer final {
public:
    explicit AudioRingBuffer(std::size_t capacityFrames);
    ~AudioRingBuffer() = default;
    AudioRingBuffer(const AudioRingBuffer&) = delete;
    AudioRingBuffer& operator=(const AudioRingBuffer&) = delete;
    AudioRingBuffer(AudioRingBuffer&&) = delete;
    AudioRingBuffer& operator=(AudioRingBuffer&&) = delete;

    [[nodiscard]] bool valid() const noexcept { return samples_ != nullptr; }
    [[nodiscard]] std::size_t capacityFrames() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t readableFrames() const noexcept;
    [[nodiscard]] std::size_t writableFrames() const noexcept;
    std::size_t push(const float* interleavedStereo, std::size_t frames) noexcept;
    std::size_t pop(float* interleavedStereo, std::size_t frames) noexcept;
    // Only call while producer and consumer are stopped.
    void reset() noexcept;
private:
    std::unique_ptr<float[]> samples_;
    std::size_t capacity_{};
    std::size_t mask_{};
    alignas(64) std::atomic<std::uint32_t> writeFrame_{0};
    alignas(64) std::atomic<std::uint32_t> readFrame_{0};
};
}
