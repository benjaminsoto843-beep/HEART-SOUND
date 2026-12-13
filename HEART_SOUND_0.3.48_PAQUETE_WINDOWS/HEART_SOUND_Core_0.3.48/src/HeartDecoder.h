#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace heart {
struct AudioInfo { std::int64_t frames{}; int sampleRate{}; int channels{}; double durationSeconds{}; };
// Compressed-file decoder backed by libsndfile (MP3/FLAC support depends on
// the libsndfile build). Reads are performed by the player/control thread.
class AudioDecoder final {
public:
    AudioDecoder();
    ~AudioDecoder();
    AudioDecoder(AudioDecoder&&) noexcept;
    AudioDecoder& operator=(AudioDecoder&&) noexcept;
    AudioDecoder(const AudioDecoder&) = delete;
    AudioDecoder& operator=(const AudioDecoder&) = delete;
    bool open(const std::string& path, std::string& error);
    void close() noexcept;
    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] AudioInfo info() const noexcept;
    // Decodes up to maxFrames into interleaved stereo Float32. Mono is
    // duplicated; multichannel input is downmixed conservatively.
    std::size_t readStereo(float* output, std::size_t maxFrames, std::string& error);
    bool seek(std::int64_t frame, std::string& error);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
