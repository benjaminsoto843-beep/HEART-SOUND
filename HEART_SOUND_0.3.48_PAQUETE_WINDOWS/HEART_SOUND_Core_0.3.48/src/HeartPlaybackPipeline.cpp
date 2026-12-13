#include "HeartPlaybackPipeline.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace heart {
PlaybackPipeline::PlaybackPipeline(std::size_t ringCapacityFrames, std::size_t decodeBlockFrames)
    : ring_(ringCapacityFrames) {
    if (decodeBlockFrames > 0 && decodeBlockFrames <= (1U << 20U) &&
        decodeBlockFrames <= std::numeric_limits<std::size_t>::max() / (2U * sizeof(float))) {
        try {
            decodeScratch_.resize(decodeBlockFrames * 2U);
            resampleInputScratch_.resize((decodeBlockFrames + 32U) * 2U);
        } catch (...) { decodeScratch_.clear(); resampleInputScratch_.clear(); }
    }
}

bool PlaybackPipeline::start(AudioDecoder& decoder, Settings settings) noexcept {
    if (running() || !ring_.valid() || decodeScratch_.empty() || !decoder.isOpen()) return false;
    const auto info = decoder.info();
    if (info.sampleRate < 8000 || info.sampleRate > 384000 || info.frames < 0) return false;
    settings.sampleRate = static_cast<double>(info.sampleRate);
    sourceRateHz_ = info.sampleRate;
    outputRateHz_ = info.sampleRate;
    resamplePendingFrames_ = 0;
    if (!outputConverter_.configure(sourceRateHz_, outputRateHz_)) return false;
    if (!dsp_.configure(settings)) return false;
    ring_.reset();
    decoder_ = &decoder;
    endOfStream_.store(false, std::memory_order_relaxed);
    playbackEnabled_.store(true, std::memory_order_release);
    underrunFrames_.store(0, std::memory_order_relaxed);
    renderedOutputFrames_.store(0, std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);
    return true;
}

void PlaybackPipeline::stop() noexcept {
    running_.store(false, std::memory_order_release);
    playbackEnabled_.store(false, std::memory_order_release);
    decoder_ = nullptr;
    endOfStream_.store(false, std::memory_order_relaxed);
    // The caller must stop/join the audio callback and decoder worker first.
    ring_.reset();
    dsp_.reset();
}

std::size_t PlaybackPipeline::pumpDecoder(std::string& error) {
    if (!running() || decoder_ == nullptr) { error = "Pipeline detenido o decodificador no disponible."; return 0; }
    const auto writable = ring_.writableFrames();
    const auto capacity = decodeScratch_.size() / 2U;
    const auto request = std::min(writable, capacity);
    if (request == 0) { error.clear(); return 0; }
    const auto decoded = decoder_->readStereo(decodeScratch_.data(), request, error);
    if (!error.empty()) return 0;
    if (decoded == 0) { endOfStream_.store(true, std::memory_order_release); return 0; }
    const auto pushed = ring_.push(decodeScratch_.data(), decoded);
    // With one producer, writable space cannot shrink between query and push.
    // A short push is nevertheless handled safely; unqueued decoded frames are
    // discarded rather than written beyond the ring.
    if (pushed != decoded) error = "El buffer aceptó menos frames de los decodificados.";
    return pushed;
}

void PlaybackPipeline::render(float* output, std::size_t frames) noexcept {
    if (output == nullptr || frames == 0) return;
    if (!running() || !playbackEnabled_.load(std::memory_order_acquire)) {
        std::fill_n(output, frames * 2U, 0.0F);
        return;
    }
    const auto received = ring_.pop(output, frames);
    if (received < frames) {
        std::fill(output + received * 2U, output + frames * 2U, 0.0F);
        underrunFrames_.fetch_add(static_cast<std::uint64_t>(frames - received), std::memory_order_relaxed);
    }
    dsp_.process(output, frames);
}
bool PlaybackPipeline::prepareOutputRate(std::uint32_t outputRateHz) noexcept {
    // Must be called after start() and before the device callback is launched.
    if (!running() || outputRateHz < 8000 || outputRateHz > 384000 ||
        resampleInputScratch_.empty()) return false;
    if (!outputConverter_.configure(sourceRateHz_, outputRateHz)) return false;
    outputRateHz_ = outputRateHz;
    resamplePendingFrames_ = 0;
    return true;
}

void PlaybackPipeline::renderAtOutputRate(float* output, std::size_t outputFrames) noexcept {
    if (output == nullptr || outputFrames == 0) return;
    if (!running() || !playbackEnabled_.load(std::memory_order_acquire) ||
        !outputConverter_.configured() || resampleInputScratch_.empty()) {
        std::fill_n(output, outputFrames * 2U, 0.0F);
        return;
    }

    const std::size_t inputCapacity = resampleInputScratch_.size() / 2U;
    std::size_t producedTotal = 0;
    while (producedTotal < outputFrames) {
        // Refill only the free tail; already buffered FIR look-ahead remains intact.
        if (resamplePendingFrames_ < inputCapacity) {
            const auto writable = inputCapacity - resamplePendingFrames_;
            const auto received = ring_.pop(resampleInputScratch_.data() + resamplePendingFrames_ * 2U, writable);
            if (received > 0) {
                dsp_.process(resampleInputScratch_.data() + resamplePendingFrames_ * 2U, received);
                resamplePendingFrames_ += received;
            }
        }
        if (resamplePendingFrames_ <= 8U) {
            const auto missing = outputFrames - producedTotal;
            std::fill_n(output + producedTotal * 2U, missing * 2U, 0.0F);
            underrunFrames_.fetch_add(static_cast<std::uint64_t>(missing), std::memory_order_relaxed);
            break;
        }

        std::size_t consumed = 0;
        const auto remaining = outputFrames - producedTotal;
        const auto made = outputConverter_.process(
            resampleInputScratch_.data(), resamplePendingFrames_,
            output + producedTotal * 2U, remaining, consumed);
        if (consumed > 0) {
            const auto keep = resamplePendingFrames_ - consumed;
            std::move(resampleInputScratch_.begin() + static_cast<std::ptrdiff_t>(consumed * 2U),
                      resampleInputScratch_.begin() + static_cast<std::ptrdiff_t>(resamplePendingFrames_ * 2U),
                      resampleInputScratch_.begin());
            resamplePendingFrames_ = keep;
        }
        producedTotal += made;
        if (made > 0) renderedOutputFrames_.fetch_add(static_cast<std::uint64_t>(made), std::memory_order_relaxed);
        if (made == 0 && consumed == 0) {
            const auto missing = outputFrames - producedTotal;
            std::fill_n(output + producedTotal * 2U, missing * 2U, 0.0F);
            underrunFrames_.fetch_add(static_cast<std::uint64_t>(missing), std::memory_order_relaxed);
            break;
        }
    }
}

}
