#include "HeartWasapiOutput.h"
#include <string>
#include <vector>
int main() {
#ifndef _WIN32
    std::vector<heart::WasapiDeviceInfo> devices;
    std::string error;
    if (heart::WasapiOutput::enumerateRenderDevices(devices, error)) return 1;
    if (!devices.empty()) return 2;
    if (error.empty()) return 3;
    heart::WasapiOutput output;
    heart::PlaybackPipeline pipeline(4096, 512);
    if (output.start(pipeline, 48000, error, "test-device")) return 4;
    if (error.empty()) return 5;
#endif
    return 0;
}
