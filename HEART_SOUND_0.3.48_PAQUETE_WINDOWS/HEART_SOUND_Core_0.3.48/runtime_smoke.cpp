#include "HeartPlaybackRuntime.h"
#include <string>

int main() {
    heart::PlaybackSession session;
    heart::PlaybackRuntime runtime(session);
    std::string error;
    if (runtime.start(error)) return 1;
    if (error.empty()) return 2;
    if (runtime.running()) return 3;
    runtime.stop();
    if (runtime.running()) return 4;
    session.markError();
    if (session.state() != heart::PlaybackState::Error) return 5;
    return 0;
}
