#pragma once

#include "engine.h"

#include <cstddef>
#include <cstdint>

namespace looper
{
enum class BenchmarkPhase : std::uint32_t
{
    Arming = 0,
    FirstLapOverdub = 1,
    Playback = 2,
    Overwrite = 3,
    Overdub = 4,
};

struct BenchmarkInput
{
    float recording;
    float passthrough;
};

// Pure engineering workload. Hardware controls are still scanned by main, then
// these effective requests replace them only in the benchmark build.
class BenchmarkWorkload
{
  public:
    static constexpr std::uint32_t kLengthSeconds = config::kMaxLengthSeconds;
    static std::uint32_t Apply(Controls& controls, std::uint32_t callback_count);

    static BenchmarkInput Input(std::uint32_t callback_count,
                                std::size_t block_frames, std::size_t frame)
    {
        const float recording = ((callback_count * block_frames + frame) & 32u)
                                    ? 0.1f : -0.1f;
        return {recording, -recording * 0.5f};
    }
};
}
