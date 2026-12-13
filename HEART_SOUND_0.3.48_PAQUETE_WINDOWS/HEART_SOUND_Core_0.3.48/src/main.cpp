#include "HeartDsp.h"

#include <array>
#include <iostream>

int main() {
    heart::Engine engine;
    heart::Settings settings;
    settings.directMode = false;
    settings.preampDb = 3.0F;
    settings.outputCeilingDb = -1.0F;
    settings.limiterEnabled = true;
    settings.lookaheadMs = 0.0F; // Demo uses zero latency so the short block is immediately audible.
    if (!engine.configure(settings)) {
        std::cerr << "No se pudo configurar HEART DSP.\n";
        return 1;
    }

    std::array<float, 8> demo{0.25F, -0.25F, 0.5F, -0.5F, 0.9F, -0.9F, 0.2F, -0.2F};
    engine.process(demo.data(), demo.size() / 2);
    const auto m = engine.metering();
    #ifndef HEART_SOUND_VERSION
#define HEART_SOUND_VERSION "unknown"
#endif
    std::cout << "HEART SOUND DSP core " << HEART_SOUND_VERSION << "\n"
              << "Modo: procesamiento de prueba (sin dispositivo de audio)\n"
              << "Pico entrada: " << m.inputPeak << " | pico salida: " << m.outputPeak << "\n"
              << "RMS entrada: " << m.inputRms << " | RMS salida: " << m.outputRms << "\n";
    return 0;
}
