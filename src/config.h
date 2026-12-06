#pragma once

#include <cstddef>
#include <cstdint>

namespace looper
{
namespace config
{
// First-audition defaults from specification v0.3. Keep musical tuning here.
constexpr std::size_t kTrackCount = 8;
constexpr std::uint32_t kSampleRate = 48000;
constexpr std::uint32_t kBlockSize = 48;
constexpr std::uint32_t kMinLengthSeconds = 1;
constexpr std::uint32_t kMaxLengthSeconds = 30;
constexpr std::uint32_t kStartupLengthSeconds = 10;
constexpr std::uint32_t kMaxFrames = kSampleRate * kMaxLengthSeconds;
constexpr float kRecordingGain = 1.0f;
constexpr float kRecordMonitorGain = 1.0f;
constexpr float kPassthroughGain = 1.0f;
constexpr float kPotDeadZone = 0.005f;
constexpr float kPotSmoothingSeconds = 0.010f;
constexpr float kPotMuteThreshold = 0.00001f;
constexpr float kPotUnityThreshold = 0.0001f;
constexpr float kAuditionRampSeconds = 0.005f;
constexpr float kDuckGain = 0.25118864f; // -12 dB
constexpr float kDuckAttackSeconds = 0.005f;
constexpr float kDuckReleaseSeconds = 0.100f;
constexpr float kMasterGain = 0.5f;
constexpr std::uint32_t kClipHoldMs = 500;
constexpr std::uint32_t kLedUpdateHz = 200;
constexpr std::uint32_t kOledUpdateHz = 20;
constexpr float kPlaybackLedReleaseSeconds = 0.150f;
constexpr float kPlaybackLedSilenceThreshold = 0.00001f;
constexpr float kPlaybackLedFullScale = 0.25f;
constexpr float kIoMeterReleaseSeconds = 0.300f;
constexpr float kIoMeterSilenceThreshold = 0.00001f;
constexpr float kIoMeterFloorDb = -60.0f;
constexpr std::uint32_t kGateDebounceScans = 7; // Control scans are 1 ms apart.
constexpr std::uint32_t kRecordingInputChannel = 0;
constexpr std::uint32_t kPassthroughInputChannel = 1;
constexpr std::size_t kStorageBytes = kMaxFrames * kTrackCount * sizeof(float);
static_assert(sizeof(float) == 4, "Loop storage requires 32-bit floats");
static_assert(kStorageBytes == 46080000, "Recheck the SDRAM budget after changing defaults");
static_assert(kBlockSize * 1000 == kSampleRate, "Field debounce is processed at 1 kHz");
}
}
