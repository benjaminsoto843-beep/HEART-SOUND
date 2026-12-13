#include "HeartAudioBuffer.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <new>

namespace heart {
namespace {
bool isPowerOfTwo(std::size_t value) noexcept {
    return value >= 2 && (value & (value - 1)) == 0;
}
}
AudioRingBuffer::AudioRingBuffer(std::size_t capacityFrames) {
    if (!isPowerOfTwo(capacityFrames) || capacityFrames > (static_cast<std::size_t>(1U) << 30U) || capacityFrames > (std::numeric_limits<std::size_t>::max() / (2 * sizeof(float))))
        return;
    samples_.reset(new (std::nothrow) float[capacityFrames * 2]{});
    if (!samples_) return;
    capacity_ = capacityFrames;
    mask_ = capacityFrames - 1;
}
std::size_t AudioRingBuffer::readableFrames() const noexcept {
    if (!valid()) return 0;
    const auto written = writeFrame_.load(std::memory_order_acquire);
    const auto read = readFrame_.load(std::memory_order_relaxed);
    const auto available = written - read;
    return static_cast<std::size_t>(std::min<std::uint32_t>(available, static_cast<std::uint32_t>(capacity_)));
}
std::size_t AudioRingBuffer::writableFrames() const noexcept {
    if (!valid()) return 0;
    const auto read = readFrame_.load(std::memory_order_acquire);
    const auto written = writeFrame_.load(std::memory_order_relaxed);
    const auto used = written - read;
    return used >= capacity_ ? 0 : capacity_ - static_cast<std::size_t>(used);
}
std::size_t AudioRingBuffer::push(const float* input, std::size_t frames) noexcept {
    if (!valid() || input == nullptr || frames == 0) return 0;
    const auto written = writeFrame_.load(std::memory_order_relaxed);
    const auto read = readFrame_.load(std::memory_order_acquire);
    const auto used = written - read;
    const auto freeFrames = used >= capacity_ ? 0 : capacity_ - static_cast<std::size_t>(used);
    const auto count = std::min(frames, freeFrames);
    const auto offset = static_cast<std::size_t>(written) & mask_;
    const auto first = std::min(count, capacity_ - offset);
    std::memcpy(samples_.get() + offset * 2, input, first * 2 * sizeof(float));
    if (count > first)
        std::memcpy(samples_.get(), input + first * 2, (count - first) * 2 * sizeof(float));
    writeFrame_.store(written + static_cast<std::uint32_t>(count), std::memory_order_release);
    return count;
}
std::size_t AudioRingBuffer::pop(float* output, std::size_t frames) noexcept {
    if (!valid() || output == nullptr || frames == 0) return 0;
    const auto read = readFrame_.load(std::memory_order_relaxed);
    const auto written = writeFrame_.load(std::memory_order_acquire);
    const auto available = written - read;
    const auto count = std::min<std::size_t>(frames, static_cast<std::size_t>(std::min<std::uint32_t>(available, static_cast<std::uint32_t>(capacity_))));
    const auto offset = static_cast<std::size_t>(read) & mask_;
    const auto first = std::min(count, capacity_ - offset);
    std::memcpy(output, samples_.get() + offset * 2, first * 2 * sizeof(float));
    if (count > first)
        std::memcpy(output + first * 2, samples_.get(), (count - first) * 2 * sizeof(float));
    readFrame_.store(read + static_cast<std::uint32_t>(count), std::memory_order_release);
    return count;
}
void AudioRingBuffer::reset() noexcept {
    readFrame_.store(0, std::memory_order_relaxed);
    writeFrame_.store(0, std::memory_order_relaxed);
}
}
