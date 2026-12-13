#pragma once
#include "HeartPlaybackPipeline.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace heart {
struct WasapiDeviceInfo {
    std::string id;
    std::string name;
    bool isDefault{false};
};

// Windows shared-mode WASAPI output. The stream is opened as stereo Float32 at
// the device mix rate; PlaybackPipeline converts from the track rate beforehand. The
// decoder worker must feed PlaybackPipeline::pumpDecoder independently.
class WasapiOutput final {
public:
    WasapiOutput();
    ~WasapiOutput();
    WasapiOutput(const WasapiOutput&) = delete;
    WasapiOutput& operator=(const WasapiOutput&) = delete;
    // Lists active render endpoints. On non-Windows platforms returns false.
    // Pass a device ID returned by enumerateRenderDevices() to start(); an empty
    // ID selects the current Windows default endpoint.
    static bool enumerateRenderDevices(std::vector<WasapiDeviceInfo>& devices, std::string& error);
    bool start(PlaybackPipeline& pipeline, std::uint32_t sampleRate, std::string& error,
               const std::string& deviceId = {});
    void stop() noexcept;
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::uint32_t bufferFrames() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
