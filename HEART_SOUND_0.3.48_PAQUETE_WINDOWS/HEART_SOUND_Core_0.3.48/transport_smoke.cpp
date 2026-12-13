#include "HeartPlaybackSession.h"
#include <array>
#include <cmath>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    heart::PlaybackSession session(4096, 512);
    heart::Settings settings; settings.directMode = false; settings.limiterEnabled = false; settings.lookaheadMs = 0.0F;
    std::string error;
    if (!session.open(argv[1], settings, 44100, error)) { std::cerr << error << '\n'; return 2; }
    if (session.state() != heart::PlaybackState::Playing) return 3;
    if (!session.outputPipeline().running()) return 12;
    for (int i = 0; i < 4; ++i) { (void)session.pump(error); if (!error.empty()) return 4; }
    std::array<float, 1024> audio{};
    session.render(audio.data(), 256);
    bool audible = false;
    for (float v : audio) { if (!std::isfinite(v)) return 5; audible = audible || std::abs(v) > 1.0e-6F; }
    if (!audible || !session.pause() || session.state() != heart::PlaybackState::Paused) return 6;
    audio.fill(1.0F); session.render(audio.data(), 256);
    for (std::size_t i = 0; i < 512; ++i) if (audio[i] != 0.0F) return 7;
    if (!session.seek(session.info().frames / 3, error) || !error.empty()) return 8;
    if (!session.resume() || session.state() != heart::PlaybackState::Playing) return 9;
    for (int i = 0; i < 4; ++i) { (void)session.pump(error); if (!error.empty()) return 10; }
    session.stop();
    if (session.state() != heart::PlaybackState::Stopped || session.info().frames != 0) return 11;
    if (session.outputPipeline().running()) return 13;
    std::cout << "HEART transport: open/play/pause/seek/resume/stop aprobados\n";
    return 0;
}
