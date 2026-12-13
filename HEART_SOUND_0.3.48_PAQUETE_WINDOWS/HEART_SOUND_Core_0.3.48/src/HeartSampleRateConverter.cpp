#include "HeartSampleRateConverter.h"

namespace heart {
bool SampleRateConverter::configure(std::uint32_t inputRateHz,
                                    std::uint32_t outputRateHz) noexcept {
    configured_ = false;
    if (inputRateHz < 8000 || inputRateHz > 384000 ||
        outputRateHz < 8000 || outputRateHz > 384000) return false;
    const float sourceFramesPerOutputFrame =
        static_cast<float>(inputRateHz) / static_cast<float>(outputRateHz);
    if (!resampler_.setRate(sourceFramesPerOutputFrame)) return false;
    inputRateHz_ = inputRateHz;
    outputRateHz_ = outputRateHz;
    resampler_.reset();
    configured_ = true;
    return true;
}

std::size_t SampleRateConverter::process(const float* input,
                                        std::size_t inputFrames,
                                        float* output,
                                        std::size_t outputCapacityFrames,
                                        std::size_t& consumedInputFrames) noexcept {
    consumedInputFrames = 0;
    if (!configured_) return 0;
    return resampler_.process(input, inputFrames, output, outputCapacityFrames,
                              consumedInputFrames);
}
}
