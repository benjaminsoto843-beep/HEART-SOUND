#pragma once
#include "HeartDsp.h"
#include <cstddef>
#include <cstdint>

namespace heart {
// Streaming sample-rate conversion for stereo float32 audio. The conversion
// changes the number of frames, not playback speed or musical pitch: callers
// must play the resulting frames at outputRateHz. Control-thread setup only;
// process() is allocation-free and keeps FIR history between blocks.
class SampleRateConverter final {
public:
    bool configure(std::uint32_t inputRateHz, std::uint32_t outputRateHz) noexcept;
    void reset() noexcept { resampler_.reset(); }
    std::size_t process(const float* input, std::size_t inputFrames,
                        float* output, std::size_t outputCapacityFrames,
                        std::size_t& consumedInputFrames) noexcept;
    [[nodiscard]] std::uint32_t inputRate() const noexcept { return inputRateHz_; }
    [[nodiscard]] std::uint32_t outputRate() const noexcept { return outputRateHz_; }
    [[nodiscard]] bool configured() const noexcept { return configured_; }
private:
    PlaybackRate resampler_;
    std::uint32_t inputRateHz_{};
    std::uint32_t outputRateHz_{};
    bool configured_{};
};
}
