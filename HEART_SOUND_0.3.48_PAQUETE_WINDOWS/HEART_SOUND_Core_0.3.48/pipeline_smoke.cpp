#include "HeartPlaybackPipeline.h"
#include "HeartPlaybackSession.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Uso: heart_pipeline_smoke <archivo.mp3|archivo.flac>\n";
        return 1;
    }
    heart::AudioDecoder decoder;
    std::string error;
    if (!decoder.open(argv[1], error)) {
        std::cerr << "No se pudo abrir archivo de prueba: " << error << '\n';
        return 2;
    }
    const auto metadata = decoder.info();
    if (metadata.frames <= 1024 || metadata.sampleRate < 8000 || metadata.channels < 1 ||
        !std::isfinite(metadata.durationSeconds) || metadata.durationSeconds <= 0.0) {
        std::cerr << "Metadatos del archivo de prueba no válidos.\n";
        return 10;
    }
    if (!decoder.seek(metadata.frames / 2, error) || !decoder.seek(0, error)) {
        std::cerr << "La búsqueda del decodificador falló: " << error << '\n';
        return 11;
    }
    heart::PlaybackPipeline pipeline(1024, 256);
    heart::Settings settings;
    settings.directMode = false;
    settings.limiterEnabled = false;
    settings.lookaheadMs = 0.0F;
    settings.preampDb = 1.0F;
    if (!pipeline.start(decoder, settings)) {
        std::cerr << "No se pudo iniciar el pipeline.\n";
        return 3;
    }

    std::size_t fed = 0;
    for (int i = 0; i < 4; ++i) {
        fed += pipeline.pumpDecoder(error);
        if (!error.empty()) {
            std::cerr << "Error alimentando el buffer: " << error << '\n';
            return 4;
        }
    }
    if (fed != 1024 || pipeline.bufferedFrames() != 1024) {
        std::cerr << "Cantidad inesperada de frames en el buffer.\n";
        return 5;
    }

    std::array<float, 2048> output{};
    pipeline.render(output.data(), 256);
    bool audible = false;
    for (float sample : output) {
        if (!std::isfinite(sample)) {
            std::cerr << "El render produjo una muestra no finita.\n";
            return 6;
        }
        audible = audible || std::abs(sample) > 1.0e-5F;
    }
    if (!audible || pipeline.underrunFrames() != 0) {
        std::cerr << "Render silencioso o underrun inesperado.\n";
        return 7;
    }

    // Request more frames than remain: the pipeline must zero-fill and count
    // the missing frames rather than returning uninitialized output.
    output.fill(123.0F);
    pipeline.render(output.data(), 1024);
    if (pipeline.underrunFrames() != 256) {
        std::cerr << "No contabilizó correctamente el underrun.\n";
        return 8;
    }
    for (std::size_t i = 1536; i < output.size(); ++i) {
        if (output[i] != 0.0F) {
            std::cerr << "El bloque de underrun no quedó rellenado con silencio.\n";
            return 9;
        }
    }

    // Paused output must be silent without consuming queued frames.
    if (!decoder.seek(0, error)) return 17;
    heart::PlaybackPipeline pausePipeline(1024, 256);
    if (!pausePipeline.start(decoder, settings)) return 18;
    for (int i = 0; i < 2; ++i) (void)pausePipeline.pumpDecoder(error);
    const auto queuedBeforePause = pausePipeline.bufferedFrames();
    pausePipeline.setPlaybackEnabled(false);
    output.fill(9.0F);
    pausePipeline.render(output.data(), 128);
    if (pausePipeline.bufferedFrames() != queuedBeforePause ||
        !std::all_of(output.begin(), output.begin() + 256, [](float v) { return v == 0.0F; })) {
        std::cerr << "La pausa consumió audio o no produjo silencio.\n";
        return 19;
    }
    pausePipeline.setPlaybackEnabled(true);
    pausePipeline.render(output.data(), 128);
    bool resumedAudible = false;
    for (std::size_t i = 0; i < 256; ++i) resumedAudible = resumedAudible || std::abs(output[i]) > 1.0e-5F;
    if (!resumedAudible) { std::cerr << "La reproducción no se reanudó.\n"; return 20; }
    pausePipeline.stop();

    // Exercise the newly connected device-rate path independently of the
    // source-rate render path. The converter must preserve finite audible audio.
    if (!decoder.seek(0, error)) {
        std::cerr << "No se pudo reiniciar para probar conversión: " << error << '\n';
        return 12;
    }
    heart::PlaybackPipeline convertedPipeline(2048, 512);
    if (!convertedPipeline.start(decoder, settings) ||
        !convertedPipeline.prepareOutputRate(44100)) {
        std::cerr << "No se pudo preparar el pipeline con frecuencia de dispositivo.\n";
        return 13;
    }
    for (int i = 0; i < 4; ++i) {
        (void)convertedPipeline.pumpDecoder(error);
        if (!error.empty()) {
            std::cerr << "Error alimentando conversor: " << error << '\n';
            return 14;
        }
    }
    std::array<float, 512> convertedOutput{};
    convertedPipeline.renderAtOutputRate(convertedOutput.data(), 256);
    bool convertedAudible = false;
    for (float sample : convertedOutput) {
        if (!std::isfinite(sample)) {
            std::cerr << "La conversión produjo muestras no finitas.\n";
            return 15;
        }
        convertedAudible = convertedAudible || std::abs(sample) > 1.0e-5F;
    }
    if (!convertedAudible || convertedPipeline.underrunFrames() != 0 ||
        convertedPipeline.renderedOutputFrames() != 256U) {
        std::cerr << "La ruta de frecuencia de dispositivo quedó silenciosa o tuvo underrun.\n";
        return 16;
    }
    convertedPipeline.stop();

    // Session-level seek is intentionally accepted only while paused and
    // reports the exact seek base before any new output frames are rendered.
    heart::PlaybackSession seekSession(2048, 512);
    if (!seekSession.open(argv[1], settings, 44100U, error)) {
        std::cerr << "No se pudo abrir la sesión para probar búsqueda: " << error << '\n';
        return 21;
    }
    if (seekSession.seek(metadata.frames / 2, error)) {
        std::cerr << "La sesión permitió buscar mientras estaba reproduciendo.\n";
        return 22;
    }
    if (!seekSession.pause() || !seekSession.seek(metadata.frames / 2, error)) {
        std::cerr << "La búsqueda pausada falló: " << error << '\n';
        return 23;
    }
    const double expectedPosition = metadata.durationSeconds / 2.0;
    if (std::abs(seekSession.positionSeconds() - expectedPosition) > 0.05) {
        std::cerr << "La posición tras buscar no coincide con el punto solicitado.\n";
        return 24;
    }
    if (!seekSession.resume()) return 25;
    seekSession.stop();

    std::cout << "decoder->SPSC buffer->DSP render: OK; file=" << argv[1]
              << "; rate=" << metadata.sampleRate << " Hz; channels=" << metadata.channels
              << "; decoded=" << fed << " frames; underrun_count="
              << pipeline.underrunFrames() << '\n';
    pipeline.stop();
    return 0;
}
