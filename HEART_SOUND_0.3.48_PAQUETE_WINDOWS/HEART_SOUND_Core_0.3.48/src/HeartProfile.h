#pragma once
#include "HeartDsp.h"
#include <array>
#include <filesystem>
#include <string>

namespace heart {
// A portable, versioned snapshot of the HEART SOUND DSP controls.
// Profile I/O is control-thread only; never call it from the audio callback.
struct AudioProfile {
    static constexpr unsigned kFormatVersion = 1;
    std::string name{"HEART Live"};
    Settings settings{};
    std::array<EqBand, kEqBands> bands{};

    AudioProfile() noexcept;
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool apply(Engine& engine) const noexcept;
    [[nodiscard]] bool save(const std::filesystem::path& file, std::string& error) const;
    [[nodiscard]] static bool load(const std::filesystem::path& file,
                                   AudioProfile& destination, std::string& error);
};
}
