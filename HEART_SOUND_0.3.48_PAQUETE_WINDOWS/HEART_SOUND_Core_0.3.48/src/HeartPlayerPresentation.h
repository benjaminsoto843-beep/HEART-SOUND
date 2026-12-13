#pragma once

#include "HeartPlaylistPlaybackController.h"
#include <string>

namespace heart {
// Framework-neutral presentation data. A future desktop UI can render this
// snapshot without reading the audio engine from its real-time callback.
struct PlayerPresentationSnapshot {
    std::string primaryText;
    std::string secondaryText;
    std::string trackFileNameText;
    std::string trackFormatText;
    std::string stateText;
    std::string outputText;
    std::string outputDeviceText;
    std::string bufferText;
    std::string errorText;
    std::string pauseButtonText;
    std::string resumeButtonText;
    std::string stopButtonText;
    std::string trackStatusText;
    std::string accessibilityStatusText;
    bool showPauseButton{false};
    bool showResumeButton{false};
    bool showStopButton{false};
    bool hasTrack{false};
    bool hasExplicitOutputDevice{false};
    bool isPlaying{false};
    bool isPaused{false};
    bool showError{false};
    bool showBuffer{false};
};

class PlayerPresentation final {
public:
    [[nodiscard]] static PlayerPresentationSnapshot fromStatus(const PlaybackStatus& status);
};
}
