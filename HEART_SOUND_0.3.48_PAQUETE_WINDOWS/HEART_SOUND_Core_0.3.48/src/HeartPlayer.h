#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace heart {
// Fixed-capacity playlist navigator. Track IDs are supplied by the library layer.
// All operations run on the player/control thread; no audio callback interaction.
enum class RepeatMode : std::uint8_t { Off, All, One };
class PlayerQueue final {
public:
    static constexpr std::size_t kCapacity = 4096;
    bool load(const std::uint32_t* ids, std::size_t count) noexcept;
    bool append(std::uint32_t id) noexcept;
    bool remove(std::size_t index) noexcept;
    bool select(std::size_t index) noexcept;
    bool next(std::uint32_t& id) noexcept;
    bool previous(std::uint32_t& id) noexcept;
    bool current(std::uint32_t& id) const noexcept;
    void setRepeat(RepeatMode mode) noexcept { repeat_ = mode; }
    [[nodiscard]] RepeatMode repeat() const noexcept { return repeat_; }
    bool setShuffle(bool enabled, std::uint32_t seed = 0x9E3779B9U) noexcept;
    [[nodiscard]] bool shuffle() const noexcept { return shuffled_; }
    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    [[nodiscard]] std::size_t currentIndex() const noexcept { return cursor_; }
    [[nodiscard]] std::uint32_t idAt(std::size_t index) const noexcept { return index < count_ ? order_[index] : 0U; }
    void clear() noexcept;
private:
    std::array<std::uint32_t, kCapacity> original_{};
    std::array<std::uint32_t, kCapacity> order_{};
    std::size_t count_{}, cursor_{};
    RepeatMode repeat_{RepeatMode::Off};
    bool hasCurrent_{}, shuffled_{};
    std::uint32_t randomState_{0x9E3779B9U};
    std::uint32_t random() noexcept;
    void rebuildShuffle(std::uint32_t seed) noexcept;
};
}
