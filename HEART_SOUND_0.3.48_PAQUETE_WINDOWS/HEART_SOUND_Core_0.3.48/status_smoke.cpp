#include "HeartPlaylistPlaybackController.h"
int main() {
    heart::MusicLibrary library;
    heart::LibraryPlaylist playlist;
    heart::PlaybackSession session;
    heart::PlaylistPlaybackController controller(library, playlist, session);
    const auto status = controller.status();
    if (status.state != heart::PlaybackState::Stopped) return 1;
    if (status.stateLabel != "Detenido") return 2;
    if (status.canPause || status.canResume || status.hasTrack) return 3;
    if (status.outputRunning || status.decoderFinished) return 4;
    if (status.outputBufferFrames != 0U || status.outputBufferMilliseconds != 0.0) return 5;
    if (status.outputRateHz != 48000U || status.outputRateLabel != "48 kHz") return 6;
    if (!status.trackTitle.empty() || !status.trackPath.empty()) return 7;
    if (!status.outputDeviceId.empty() || !status.errorMessage.empty()) return 8;
    return 0;
}
