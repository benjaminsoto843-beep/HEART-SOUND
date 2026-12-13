#include "HeartPlayer.h"
#include <algorithm>

namespace heart {
void PlayerQueue::clear() noexcept {
    count_ = cursor_ = 0; hasCurrent_ = false; shuffled_ = false;
    repeat_ = RepeatMode::Off;
}
bool PlayerQueue::load(const std::uint32_t* ids, std::size_t count) noexcept {
    if ((ids == nullptr && count != 0) || count > kCapacity) return false;
    clear();
    for (std::size_t i = 0; i < count; ++i) original_[i] = order_[i] = ids[i];
    count_ = count;
    return true;
}
bool PlayerQueue::append(std::uint32_t id) noexcept {
    if (count_ == kCapacity) return false;
    original_[count_] = order_[count_] = id;
    ++count_;
    if (shuffled_ && count_ > 1) {
        const std::size_t j = static_cast<std::size_t>(random()) % count_;
        std::swap(order_[count_ - 1], order_[j]);
    }
    return true;
}
bool PlayerQueue::remove(std::size_t index) noexcept {
    if (index >= count_) return false;
    const std::uint32_t removed = order_[index];
    // Find the matching occurrence in the original list too; duplicate track IDs
    // are valid in a playlist and must not cause a different occurrence to vanish.
    std::size_t occurrence = 0;
    for (std::size_t i = 0; i < index; ++i)
        if (order_[i] == removed) ++occurrence;
    for (std::size_t i = 0; i < count_; ++i) {
        if (original_[i] == removed) {
            if (occurrence == 0) {
                for (std::size_t j = i + 1; j < count_; ++j) original_[j - 1] = original_[j];
                break;
            }
            --occurrence;
        }
    }
    for (std::size_t i = index + 1; i < count_; ++i) order_[i - 1] = order_[i];
    --count_;
    if (count_ == 0) { cursor_ = 0; hasCurrent_ = false; }
    else if (index < cursor_) --cursor_;
    else if (cursor_ >= count_) cursor_ = count_ - 1;
    return true;
}
bool PlayerQueue::select(std::size_t index) noexcept {
    if (index >= count_) return false;
    cursor_ = index; hasCurrent_ = true; return true;
}
bool PlayerQueue::current(std::uint32_t& id) const noexcept {
    if (!hasCurrent_ || cursor_ >= count_) return false;
    id = order_[cursor_]; return true;
}
bool PlayerQueue::next(std::uint32_t& id) noexcept {
    if (count_ == 0) return false;
    if (!hasCurrent_) { cursor_ = 0; hasCurrent_ = true; }
    else if (repeat_ == RepeatMode::One) { /* stay on current track */ }
    else if (cursor_ + 1 < count_) ++cursor_;
    else if (repeat_ == RepeatMode::All) cursor_ = 0;
    else return false;
    id = order_[cursor_]; return true;
}
bool PlayerQueue::previous(std::uint32_t& id) noexcept {
    if (count_ == 0) return false;
    if (!hasCurrent_) { cursor_ = 0; hasCurrent_ = true; }
    else if (repeat_ == RepeatMode::One) { /* stay on current track */ }
    else if (cursor_ > 0) --cursor_;
    else if (repeat_ == RepeatMode::All) cursor_ = count_ - 1;
    else return false;
    id = order_[cursor_]; return true;
}
std::uint32_t PlayerQueue::random() noexcept {
    std::uint32_t x = randomState_;
    x ^= x << 13U; x ^= x >> 17U; x ^= x << 5U;
    randomState_ = x == 0 ? 0xA341316CU : x;
    return randomState_;
}
void PlayerQueue::rebuildShuffle(std::uint32_t seed) noexcept {
    randomState_ = seed == 0 ? 0x9E3779B9U : seed;
    for (std::size_t i = 0; i < count_; ++i) order_[i] = original_[i];
    for (std::size_t i = count_; i > 1; --i) {
        const std::size_t j = static_cast<std::size_t>(random()) % i;
        std::swap(order_[i - 1], order_[j]);
    }
    cursor_ = 0; hasCurrent_ = false;
}
bool PlayerQueue::setShuffle(bool enabled, std::uint32_t seed) noexcept {
    if (enabled == shuffled_) return true;
    std::uint32_t currentId{};
    const bool hadCurrent = current(currentId);
    shuffled_ = enabled;
    if (enabled) rebuildShuffle(seed);
    else {
        for (std::size_t i = 0; i < count_; ++i) order_[i] = original_[i];
        cursor_ = 0; hasCurrent_ = false;
    }
    // Toggling shuffle must not unexpectedly change the song currently playing.
    if (hadCurrent) {
        for (std::size_t i = 0; i < count_; ++i) {
            if (order_[i] == currentId) { cursor_ = i; hasCurrent_ = true; break; }
        }
    }
    return true;
}
}
