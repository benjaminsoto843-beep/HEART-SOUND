#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
namespace heart {
inline constexpr std::size_t kEqBands=10, kCommandQueueCapacity=64;
struct EqBand { float frequencyHz{}; float gainDb{}; float q{1.0F}; bool enabled{false}; };
struct Settings { double sampleRate{48000.0}; float preampDb{0.0F}; float outputCeilingDb{-1.0F}; float limiterReleaseMs{100.0F}; float lookaheadMs{5.0F}; bool directMode{true}; bool limiterEnabled{true}; };
struct Metering { float inputPeak{}, outputPeak{}, inputRms{}, outputRms{}; std::uint64_t clippedSamples{}; };
// One control-thread producer (including all post* calls), one audio-thread consumer.
// configure/setBand/reset require a stopped stream. Use post* for live changes.
// Bounded in-memory RIFF/WAVE decoder for local-file playback prototypes.
// The caller owns the source bytes; readFrames() is allocation-free. Supports
// mono/stereo PCM 8/16/24/32-bit and IEEE float32. Unsupported encodings fail.
struct WaveInfo { std::uint32_t sampleRate{}; std::uint16_t channels{};
                  std::uint16_t bitsPerSample{}; std::uint64_t totalFrames{}; };
class WaveDecoder final {
public:
 bool open(const std::uint8_t* bytes, std::size_t size) noexcept;
 void close() noexcept { bytes_ = nullptr; size_ = dataOffset_ = dataBytes_ = position_ = 0; info_ = {}; formatTag_ = 0; blockAlign_ = 0; }
 // Seeking is constant-time and bounded to [0, totalFrames]. Call from the player/control thread.
 bool seekFrame(std::uint64_t frame) noexcept;
 bool rewind() noexcept { return seekFrame(0); }
 [[nodiscard]] double durationSeconds() const noexcept { return info_.sampleRate ? static_cast<double>(info_.totalFrames) / static_cast<double>(info_.sampleRate) : 0.0; }
 std::size_t readFrames(float* stereoOutput, std::size_t capacityFrames) noexcept;
 [[nodiscard]] const WaveInfo& info() const noexcept { return info_; }
 [[nodiscard]] std::uint64_t positionFrames() const noexcept { return position_; }
 [[nodiscard]] bool isOpen() const noexcept { return bytes_ != nullptr; }
private:
 const std::uint8_t* bytes_{}; std::size_t size_{}, dataOffset_{}, dataBytes_{};
 std::uint64_t position_{}; WaveInfo info_{}; std::uint16_t formatTag_{}, blockAlign_{};
};

// Streaming stereo playback-rate resampler. A rate change alters speed and pitch
// together (the intended basic Slowed/Speed-Up/Nightcore behavior). Call setRate
// and reset while playback is stopped; process is allocation-free.
class PlaybackRate final {
public:
 bool setRate(float rate) noexcept;
 void reset() noexcept { phase_ = 0.0; historyWrite_ = historyCount_ = 0; for (auto& frame : history_) frame = {}; }
 // Input is interleaved stereo. Keep unconsumed input and append new frames when
 // needed: the FIR requires eight future source frames. Returns produced frames
 // and reports how many input frames the caller may discard from the front.
 std::size_t process(const float* input, std::size_t inputFrames,
                     float* output, std::size_t outputCapacity,
                     std::size_t& consumedFrames) noexcept;
 [[nodiscard]] float rate() const noexcept { return rate_; }
private:
 static constexpr std::size_t kTaps=16, kPhases=256, kHistory=8;
 float rate_{1.0F};
 double phase_{0.0};
 std::array<std::array<float,kTaps>,kPhases> coefficients_{};
 std::array<std::array<float,2>,kHistory> history_{};
 std::size_t historyWrite_{0}, historyCount_{0};
 void buildKernel() noexcept;
};

class Engine final {
public:
 Engine(); bool configure(const Settings&) noexcept; bool setBand(std::size_t,const EqBand&) noexcept;
 bool postSettings(const Settings&) noexcept; bool postBand(std::size_t,const EqBand&) noexcept;
 bool postDirectMode(bool) noexcept; bool postLimiterEnabled(bool) noexcept; void reset() noexcept;
 void process(float*,std::size_t) noexcept; [[nodiscard]] Metering metering() const noexcept; [[nodiscard]] std::uint32_t latencyFrames() const noexcept { return reportedLatencyFrames_.load(std::memory_order_relaxed); }
 [[nodiscard]] const Settings& settings() const noexcept { return controlSettings_; }
private:
 struct Coeff { double b0{1},b1{},b2{},a1{},a2{}; };
 struct Biquad {
  Coeff c{}, oldC{};
  double z1L{},z2L{},z1R{},z2R{};
  double oldZ1L{},oldZ2L{},oldZ1R{},oldZ2R{};
  bool active{false}, oldActive{false};
  std::uint32_t fadeRemaining{};
  void clear() noexcept;
  void set(const Coeff& x,bool on) noexcept;
  float process(float,bool) noexcept;
 };
 enum class Type:std::uint8_t { Settings,Band,Direct,Limiter };
 struct Command { Type type{Type::Direct}; Settings settings{}; Coeff coeff{}; std::uint32_t index{}; bool enabled{}; float gain{},release{},ceiling{}; };
 static float dbToGain(float) noexcept; static float finiteOrZero(float) noexcept;
 static bool validSettings(const Settings&) noexcept; static bool validBand(const EqBand&) noexcept;
 static Coeff makePeaking(double,double,double,double) noexcept;
 bool enqueue(const Command&) noexcept; bool dequeue(Command&) noexcept; void apply(const Command&) noexcept; void drain() noexcept;
 Settings controlSettings_{},activeSettings_{}; std::array<EqBand,kEqBands> controlBands_{}; std::array<Biquad,kEqBands> filters_{};
 static constexpr std::size_t kDelayCapacity=4096, kPeakDequeCapacity=8192;
 std::array<float,kDelayCapacity> delayL_{},delayR_{};
 std::array<float,kPeakDequeCapacity> peakValues_{};
 std::array<std::uint64_t,kPeakDequeCapacity> peakIndices_{};
 std::uint64_t frameIndex_{0},peakHead_{0},peakTail_{0};
 std::size_t lookaheadFrames_{240}; std::size_t controlLookaheadFrames_{240}; std::atomic<std::uint32_t> reportedLatencyFrames_{240};
 float preampGain_{1},limiterGain_{1},limiterReleaseCoefficient_{0.999F},ceilingGain_{0.8912509F};
 std::array<Command,kCommandQueueCapacity> queue_{}; alignas(64) std::atomic<std::size_t> write_{0}; alignas(64) std::atomic<std::size_t> read_{0};
 std::atomic<float> inPeak_{0},outPeak_{0},inRms_{0},outRms_{0}; std::atomic<std::uint64_t> clipped_{0};
};
}
